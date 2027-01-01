"""A real offscreen rendering smoke test on synthetic pixels and geometry.

Called by ci_shaders.py --profile gl --smoke. No ROM/model/texture assets.
"""
import ctypes as C

from ci_shaders import P, I, U, F, check

RGBA = 0x1908
UNSIGNED_BYTE = 0x1401
TEXTURE_2D = 0x0DE1
ARRAY_BUFFER = 0x8892
UNIFORM_BUFFER = 0x8A11


def smoke(mesa, sources):
    gl = mesa.gl
    programs = {name: (vert, frag) for name, vert, frag in sources}
    bg = mesa.program("bg_copy", *programs["bg_copy"])
    sprite = mesa.program("fe_sprite", *programs["fe_sprite"])

    def create(kind):
        item = U()
        gl("glGen" + kind, None, [I, P], 1, C.byref(item))
        check(item.value, f"Failed to create {kind}")
        return item.value

    def expect_pixel(x, y, expected):
        pixel = (C.c_ubyte * 4)()
        gl("glReadPixels", None, [I, I, I, I, U, U, P],
           x, y, 1, 1, RGBA, UNSIGNED_BYTE, pixel)
        actual = tuple(pixel)
        check(all(abs(a - e) <= 1 for a, e in zip(actual, expected)),
              f"Pixel ({x}, {y}): expected {expected}, got {actual}")

    def use(program, sampler):
        gl("glUseProgram", None, [U], program)
        loc = gl("glGetUniformLocation", I, [U, C.c_char_p], program, sampler)
        check(loc >= 0, f"No active sampler {sampler}")
        gl("glUniform1i", None, [I, I], loc, 0)

    vao = create("VertexArrays")
    gl("glBindVertexArray", None, [U], vao)
    buffer = create("Buffers")
    gl("glBindBuffer", None, [U, U], ARRAY_BUFFER, buffer)
    # Four vertices in a strip, with both position and texture coordinate.
    vertices = (F * 16)(0, 0, 0, 0, 1, 0, 1, 0, 0, 1, 0, 1, 1, 1, 1, 1)
    gl("glBufferData", None, [U, C.c_ssize_t, P, U],
       ARRAY_BUFFER, C.sizeof(vertices), vertices, 0x88E4)
    for index in (0, 1):
        gl("glEnableVertexAttribArray", None, [U], index)
        gl("glVertexAttribPointer", None, [U, I, U, C.c_ubyte, I, P],
           index, 2, 0x1406, 0, 16, P(index * 8))

    tex = create("Textures")
    gl("glActiveTexture", None, [U], 0x84C0)
    gl("glBindTexture", None, [U, U], TEXTURE_2D, tex)
    for param, value in ((0x2801, 0x2600), (0x2800, 0x2600),
                         (0x2802, 0x812F), (0x2803, 0x812F)):
        gl("glTexParameteri", None, [U, U, I], TEXTURE_2D, param, value)
    # RGBA8: bottom-left red, bottom-right green, top-left blue, top-right white.
    pixels = (C.c_ubyte * 16)(240, 0, 0, 255, 0, 180, 0, 255,
                             0, 0, 200, 255, 220, 200, 180, 255)
    gl("glTexImage2D", None, [U, I, I, I, I, I, U, U, P],
       TEXTURE_2D, 0, 0x8058, 2, 2, 0, RGBA, UNSIGNED_BYTE, pixels)

    gl("glViewport", None, [I, I, I, I], 0, 0, 32, 32)
    gl("glDisable", None, [U], 0x0BD0)  # Dithering
    gl("glClearColor", None, [F, F, F, F], 0, 0, 0, 1)
    gl("glClear", None, [U], 0x4000)
    use(bg, b"uTex")
    gl("glDrawArrays", None, [U, I, I], 0x0005, 0, 4)
    for x, y, colour in ((4, 4, (240, 0, 0, 255)), (28, 4, (0, 180, 0, 255)),
                         (4, 28, (0, 0, 200, 255)), (28, 28, (220, 200, 180, 255))):
        expect_pixel(x, y, colour)

    # The actual frontend sprite shader consumes a std140 uniform block.
    # Cover only the centre half-width/height, tint red by 1/2; no sheen.
    block = (F * 20)(1, 0, -0.5, 0, 0, 1, -0.5, 0,
                     0.5, 1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0)
    ubo = create("Buffers")
    gl("glBindBuffer", None, [U, U], UNIFORM_BUFFER, ubo)
    gl("glBufferData", None, [U, C.c_ssize_t, P, U],
       UNIFORM_BUFFER, C.sizeof(block), block, 0x88E4)
    index = gl("glGetUniformBlockIndex", U, [U, C.c_char_p], sprite, b"Block")
    check(index != 0xFFFFFFFF, "Sprite's uniform block not active")
    gl("glUniformBlockBinding", None, [U, U, U], sprite, index, 0)
    gl("glBindBufferBase", None, [U, U, U], UNIFORM_BUFFER, 0, ubo)
    use(sprite, b"uImage")
    gl("glDrawArrays", None, [U, I, I], 0x0005, 0, 4)
    expect_pixel(10, 10, (120, 0, 0, 255))
    expect_pixel(22, 22, (110, 200, 180, 255))
    expect_pixel(4, 4, (240, 0, 0, 255))
    error = gl("glGetError", U, [])
    check(error == 0, f"GL error: 0x{error:04x}")
    print("Mesa render smoke: generated background and sprite shaders, texture upload,"
          " vertex data, uniform block and seven pixel checks passed")
