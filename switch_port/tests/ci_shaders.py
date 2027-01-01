#!/usr/bin/env python3
"""Validate the actual generated GLSL with headless Mesa, without game assets."""
import argparse
import ctypes as C
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

PORT = Path(__file__).resolve().parents[1]
PROFILES = {"gl": (4, 3, False), "gl41": (4, 1, False),
            "gles": (3, 1, True), "gles30": (3, 0, True)}
P, I, U, F = C.c_void_p, C.c_int, C.c_uint, C.c_float


def check(condition, message):
    if not condition:
        raise RuntimeError(message)


def generated_sources(profile, directory):
    subprocess.run([sys.executable, str(PORT / "scripts/shaders.py"), profile, str(directory)],
                   check=True)
    library = directory / "generated.so"
    subprocess.run([*shlex.split(os.environ.get("CC", "cc")), "-std=c11", "-shared", "-fPIC",
                    "-I", str(directory), "-I", str(PORT / "include"),
                    str(directory / f"nx_shaders_{profile}.c"), "-o", str(library)], check=True)
    # Extract the same C table consumed by the renderer, not reimplemented GLSL.
    module = C.CDLL(str(library))
    declared = [line.split("#", 1)[0].split()[0] for line in
                (PORT / "shaders/programs.txt").read_text().splitlines()
                if line.split("#", 1)[0].strip()]
    header = (directory / "nx_gfx_programs.h").read_text()
    count = sum(line.strip().startswith("NXG_PROG_") for line in header.splitlines())
    check(count == len(declared) and count > 0, "Generated shader count does not match declarations")
    check(len(set(declared)) == count, "Duplicate program declarations")
    names = (C.c_char_p * count).in_dll(module, "kNxGfxProgramNames")
    sources = ((C.c_char_p * 2) * count).in_dll(module, "kNxGfxShaderGl")
    check([name.decode() for name in names] == declared, "Generated shader names/order changed")
    return [(name.decode(), stages[0], stages[1]) for name, stages in zip(names, sources)]


class Mesa:
    def __init__(self, profile):
        major, minor, es = PROFILES[profile]
        self.egl = C.CDLL("libEGL.so.1")
        self.egl.eglGetProcAddress.argtypes = [C.c_char_p]
        self.egl.eglGetProcAddress.restype = P

        def call(name, result, args, *values):
            fn = getattr(self.egl, name)
            fn.restype, fn.argtypes = result, args
            return fn(*values)

        self.call = call
        self.display = call("eglGetDisplay", P, [P], None)
        check(self.display, "eglGetDisplay failed")
        check(call("eglInitialize", U, [P, P, P], self.display, None, None), "eglInitialize failed")
        # Pbuffer, RGBA8, OpenGL or ES3 capability.
        config_attrs = (I * 13)(0x3033, 1, 0x3024, 8, 0x3023, 8, 0x3022, 8,
                                0x3021, 8, 0x3040, 0x40 if es else 8, 0x3038)
        config, count = P(), I()
        check(call("eglChooseConfig", U, [P, P, P, I, P], self.display, config_attrs,
                   C.byref(config), 1, C.byref(count)) and count.value == 1,
              "No matching EGL configuration")
        check(call("eglBindAPI", U, [U], 0x30A0 if es else 0x30A2), "eglBindAPI failed")
        attrs = [0x3098, major, 0x30FB, minor]
        if not es:
            attrs += [0x30FD, 1]  # core profile
        attrs += [0x3038]
        self.context = call("eglCreateContext", P, [P, P, P, P], self.display, config,
                            None, (I * len(attrs))(*attrs))
        check(self.context, "eglCreateContext failed")
        self.surface = call("eglCreatePbufferSurface", P, [P, P, P], self.display, config,
                            (I * 5)(0x3057, 32, 0x3056, 32, 0x3038))
        check(self.surface, "eglCreatePbufferSurface failed")
        check(call("eglMakeCurrent", U, [P, P, P, P], self.display, self.surface,
                   self.surface, self.context), "eglMakeCurrent failed")
        version = self.gl("glGetString", C.c_char_p, [U], 0x1F02)
        renderer = self.gl("glGetString", C.c_char_p, [U], 0x1F01)
        print(f"{profile}: {version.decode()} / {renderer.decode()}", flush=True)
        expected = ("OpenGL ES " if es else "") + f"{major}.{minor} "
        check(version.decode().startswith(expected), f"Wrong GL version: {version!r}")

    def gl(self, name, result, args, *values):
        ptr = self.egl.eglGetProcAddress(name.encode())
        check(ptr, f"Missing GL entry point: {name}")
        return C.CFUNCTYPE(result, *args)(ptr)(*values)

    def shader(self, source, stage, name):
        gl = self.gl
        obj = gl("glCreateShader", U, [U], stage)
        check(obj, f"{name}: glCreateShader returned zero")
        code = C.c_char_p(source)
        gl("glShaderSource", None, [U, I, P, P], obj, 1, C.byref(code), None)
        gl("glCompileShader", None, [U], obj)
        status = I()
        gl("glGetShaderiv", None, [U, U, P], obj, 0x8B81, C.byref(status))
        if not status.value:
            n = I()
            gl("glGetShaderiv", None, [U, U, P], obj, 0x8B84, C.byref(n))
            log = C.create_string_buffer(max(1, n.value))
            gl("glGetShaderInfoLog", None, [U, I, P, P], obj, len(log), None, log)
            raise RuntimeError(f"{name}: shader compilation failed:\n{log.value.decode(errors='replace')}")
        return obj

    def program(self, name, vert, frag):
        gl = self.gl
        vs = self.shader(vert, 0x8B31, f"{name} vertex")
        fs = self.shader(frag, 0x8B30, f"{name} fragment")
        obj = gl("glCreateProgram", U, [])
        check(obj, f"{name}: glCreateProgram returned zero")
        gl("glAttachShader", None, [U, U], obj, vs)
        gl("glAttachShader", None, [U, U], obj, fs)
        gl("glLinkProgram", None, [U], obj)
        status = I()
        gl("glGetProgramiv", None, [U, U, P], obj, 0x8B82, C.byref(status))
        if not status.value:
            n = I()
            gl("glGetProgramiv", None, [U, U, P], obj, 0x8B84, C.byref(n))
            log = C.create_string_buffer(max(1, n.value))
            gl("glGetProgramInfoLog", None, [U, I, P, P], obj, len(log), None, log)
            raise RuntimeError(f"{name}: program link failed:\n{log.value.decode(errors='replace')}")
        gl("glDeleteShader", None, [U], vs)
        gl("glDeleteShader", None, [U], fs)
        return obj

    def close(self):
        self.call("eglMakeCurrent", U, [P, P, P, P], self.display, None, None, None)
        self.call("eglDestroySurface", U, [P, P], self.display, self.surface)
        self.call("eglDestroyContext", U, [P, P], self.display, self.context)
        self.call("eglTerminate", U, [P], self.display)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--profile", choices=PROFILES, required=True)
    parser.add_argument("--smoke", action="store_true", help="render and check synthetic scene instead")
    args = parser.parse_args()
    major, minor, es = PROFILES[args.profile]
    # Force exactly the target version rather than accepting a newer context.
    os.environ.update(EGL_PLATFORM="surfaceless", LIBGL_ALWAYS_SOFTWARE="1",
                      MESA_SHADER_CACHE_DISABLE="true",
                      MESA_GL_VERSION_OVERRIDE=f"{major}.{minor}",
                      MESA_GLES_VERSION_OVERRIDE=f"{major}.{minor}")
    with tempfile.TemporaryDirectory(prefix="pinball-shaders-") as tmp:
        sources = generated_sources(args.profile, Path(tmp))
        mesa = Mesa(args.profile)
        try:
            if args.smoke:
                from ci_graphics import smoke
                smoke(mesa, sources)
            else:
                failures = []
                for name, vert, frag in sources:
                    try:
                        program = mesa.program(name, vert, frag)
                        mesa.gl("glDeleteProgram", None, [U], program)
                    except RuntimeError as exc:
                        failures.append(str(exc))
                check(not failures, "\n".join(failures))
                print(f"Compiled and linked all {len(sources)} generated {args.profile} programs")
        finally:
            mesa.close()


if __name__ == "__main__":
    main()
