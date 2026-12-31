#!/usr/bin/env python3
"""The Xcode project of the iPhone's build, whole: open it and run.

  make_xcode.py UPSTREAM DATA_DIR OUT
  make_xcode.py --from PROJECT [OUT]    (on the Mac)

--from makes it with today's code and what PROJECT, made on Linux once, has of
what is generated there (art, shaders, texts, tables, the game's data), with a
word if that may have changed since. It needs nothing but Python. OUT is PROJECT
itself if not given. Only the files that are different are written, so Xcode
compiles only those, and the team chosen in Xcode is kept. What is edited inside
OUT is lost: edit the repository's files.

UPSTREAM is build/upstream with the host build made (PHONE=1), DATA_DIR the
game's data as Mach-O assembly without the ROM's bytes (elf2macho.py). What
GNU's linker does for the other builds is done here in the sources:

- --wrap=NAME: each file is given #defines, NAME as __real_NAME in the one that
  defines it and as __wrap_NAME in those that call it;
- the game's own memory (scripts/game_ram.py's table): its variables go to
  two sections of their own, whose ends the linker names.

XCODE_ADDON=FILE.py (in the environment) puts an add-on in the project
(switch_port/include/fe_addon.h). The file has WRAPPED, the names it puts
itself around, and add(kit), which writes its sources with what is here and
returns {'defines': [], 'headers': [], 'ldflags': []} for the target.
"""
import glob, hashlib, importlib.util, os, re, shutil, subprocess, sys

HERE = os.path.dirname(os.path.dirname(os.path.dirname(os.path.realpath(__file__))))
FROM = None
if sys.argv[1:2] == ['--from'] and len(sys.argv) in (3, 4):
    UP, DATA, FROM, OUT = HERE, None, os.path.abspath(sys.argv[2]), os.path.abspath(sys.argv[-1])
elif len(sys.argv) == 4:
    UP, DATA, OUT = (os.path.abspath(p) for p in sys.argv[1:4])
else:
    sys.exit(__doc__)
SP = f'{UP}/switch_port'
GEN = f'{SP}/build/host-import-phone'
WRAPPED = ('m4aSongNumStart m4aSongNumStartOrChange m4aSongNumStartOrContinue m4aSongNumStop m4aSongNumContinue '
           'm4aMPlayAllStop m4aMPlayAllContinue m4aMPlayStop m4aMPlayContinue m4aMPlayFadeOut m4aMPlayFadeOutTemporarily '
           'm4aMPlayFadeIn m4aMPlayImmInit m4aMPlayTempoControl m4aMPlayVolumeControl m4aMPlayPitchControl '
           'm4aMPlayPanpotControl MPlayStart MPlayContinue MPlayFadeOut SetPokemonCryTone PlayRumble '
           'UpdateRubyBoardAnimations UpdateSapphireBoardAnimations LoadSpriteSets').split()
ADDON = None
if os.environ.get('XCODE_ADDON'):
    spec = importlib.util.spec_from_file_location('xcode_addon', os.environ['XCODE_ADDON'])
    ADDON = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(ADDON)
    WRAPPED += ADDON.WRAPPED
EXTRA = {'defines': [], 'headers': [], 'ldflags': []}
NAME = 'PokePinball'
VERSION = re.search(r'^GAME_VERSION\s*[:?]?=\s*(\S+)', open(f'{SP}/product.mk').read(), re.M)[1]


def read(p):
    return open(p, encoding='utf-8', errors='surrogateescape').read()


WRITTEN, CHANGED = set(), []  # every file of this run, and those that were not already so


def put(p, data):
    WRITTEN.add(os.path.normpath(p))
    if os.path.isfile(p):
        with open(p, 'rb') as f:
            if f.read() == data:
                return
    CHANGED.append(os.path.relpath(p, OUT))
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, 'wb') as f:
        f.write(data)


def write(p, text):
    put(p, text.encode('utf-8', 'surrogateescape'))


def defines(text):
    code = re.sub(r'/\*.*?\*/|//[^\n]*', '', text, flags=re.S)
    return {n for n in WRAPPED if re.search(rf'^[A-Za-z_][\w \t\*]*\b{n}\s*\([^;{{]*\)\s*\{{', code, re.M)}


def wrap(text, keep=()):
    """(Only the names the file has: a #define for the rest says nothing.)"""
    own, out = defines(text), []
    for n in WRAPPED:
        if re.search(rf'\b{n}\b', text):
            out.append(f'#define {n} {"__real_" if n in own else "__wrap_"}{n}')
    return '\n'.join(out) + '\n' if out else '', own


def copy(src, dst):
    with open(src, 'rb') as f:
        put(dst, f.read())


def copytree(src, dst):
    for path in glob.glob(f'{src}/**/*', recursive=True):
        if os.path.isfile(path):
            copy(path, f'{dst}/{os.path.relpath(path, src)}')


def generated(S):
    """What the Linux build made: a refresh leaves it as it is."""
    G = f'{OUT}/Generated'
    for p in glob.glob(f'{SP}/build/tables/*.h') + glob.glob(f'{GEN}/*.h'):
        base = os.path.basename(p)
        if base in ('nx_gl_aliases.h', 'ram_aliases.h', 'fe_dex_data.h'):
            continue
        # Nothing of the original's art, not even in a branch not compiled.
        r = subprocess.run(['unifdef', '-DROM_IMPORT', p], capture_output=True)
        if r.returncode > 1:
            sys.exit(f'unifdef {p}: {r.stderr.decode()}')
        os.makedirs(G, exist_ok=True)
        open(f'{G}/{base}', 'wb').write(r.stdout)
    for n in ('fe_art.c', 'fe_text_tables.c', 'fe_credits_data.c', 'fe_news_data.c', 'nx_shaders_gles30.c'):
        copy(f'{GEN}/{n}', f'{S}/Generated/{n}')
    # gMain's fields as names of their own (gen_ram_symbols64.py), Apple's way.
    text = read(f'{GEN}/ram_aliases.h')
    a = re.findall(r'__asm__ volatile\("\.global (\w+)\\n\\t\.set \w+, gMain \+ %c0" :: "i"\((.*?)\)\);\n', text)
    if len(a) < 5:
        sys.exit('make_xcode: ram_aliases.h is not as expected')
    head = text[:text.index('#if defined(__clang__)')]
    write(f'{G}/ram_aliases.h', head + '__attribute__((used)) static void RamAliases(void)\n{\n' + ''.join(
        f'    __asm__ volatile(".globl _{n}\\n\\t.alt_entry _{n}\\n\\t.set _{n}, _gMain + %c0" :: "i"({e}));\n'
        for n, e in a) + '}\n')
    # Data.
    for p in glob.glob(f'{DATA}/*.s'):
        write(f'{S}/Data/{os.path.basename(p)}', wrap_data(read(p)))
    bss = ['/* sym_bss.txt\'s buffers, in the original\'s order (code runs from one into the next). */',
           '\t.section __DATA,__nxram_b', '\t.p2align 5']
    for line in read(f'{GEN}/ram_bss.s').splitlines()[3:]:
        line = re.sub(r'\.global (\w+)', r'.globl _\1', line)
        bss.append(re.sub(r'^(\w+):', r'_\1:', line))
    write(f'{S}/Data/ram_bss.s', '\n'.join(bss) + '\n')
    write(f'{S}/Generated/nx_game_ram.c', '''/* The game's own memory, whole, for an import to put back after playing it
 * (bridge/nx_rom_record.c): the two sections its variables are in. */
#include <stdint.h>

extern unsigned char kFrom0[] __asm("section$start$__DATA$__nxram_b"), kTo0[] __asm("section$end$__DATA$__nxram_b");
extern unsigned char kFrom1[] __asm("section$start$__DATA$__nxram_d"), kTo1[] __asm("section$end$__DATA$__nxram_d");

struct
{
    unsigned char *start;
    uint64_t size;
} gRomGameRam[2] = {{kFrom0, 0}, {kFrom1, 0}};
const uint64_t gRomGameRamCount = 2;

__attribute__((constructor)) static void Measure(void)
{
    gRomGameRam[0].size = (uint64_t)(kTo0 - kFrom0);
    gRomGameRam[1].size = (uint64_t)(kTo1 - kFrom1);
}
''')
    for n in ('menu.pack', 'sfx.pack', 'music.pack'):
        copy(f'{GEN}/{n}', f'{OUT}/Resources/{n}')
    icon(f'{SP}/icon/icon.jpg')
    # (The commit, to tell later whether any of this has changed since.)
    r = subprocess.run(['git', '-C', UP, 'rev-parse', 'HEAD'], capture_output=True, text=True)
    write(f'{OUT}/made_from.txt', (r.stdout.strip() if r.returncode == 0 else 'unknown') + ('\nwith an add-on' if ADDON else '') + '\n')


KEPT = ('Generated', 'Sources/Generated', 'Sources/Data', 'Resources')


def wrap_data(text):
    """(The game's tables of functions name some of the wrapped ones.)"""
    return re.sub(rf'(?<![\w$.])_({"|".join(WRAPPED)})(?![\w$.])', r'___wrap_\1', text)


def taken():
    """The same from the project given: what is wrapped already stays so."""
    for folder in KEPT:
        for path in glob.glob(f'{FROM}/{folder}/**/*', recursive=True):
            to = f'{OUT}/{os.path.relpath(path, FROM)}'
            if folder == 'Sources/Data':
                write(to, wrap_data(read(path)))
            elif os.path.isfile(path):
                copy(path, to)
    write(f'{OUT}/made_from.txt', read(f'{FROM}/made_from.txt').split()[0] + ('\nwith an add-on' if ADDON else '') + '\n')


# What makes that: a change in one of these may need the project made on Linux again.
MAKERS = ('data/', 'graphics/', 'sound/', 'include/', 'src/data', 'src/m4a_tables.c', 'src/platform/m4a_tables.c', 'charmap.txt', 'tools/',
          'switch_port/Makefile', 'switch_port/gameboy.mk', 'switch_port/shaders/', 'switch_port/texts/', 'switch_port/assets/', 'switch_port/art/',
          'switch_port/tools/', 'switch_port/scripts/', 'switch_port/icon/', '3ds_port/tools/board/', 'ios_port/scripts/build_xcode.sh', 'ios_port/scripts/elf2macho.py')
NOT_MAKERS = ('switch_port/tools/gb_board/', 'switch_port/scripts/check_')


def stale():
    """The files changed since the project was made that may have gone into what it keeps; None: it cannot be known."""
    made = read(f'{OUT}/made_from.txt').split()[0]
    if not shutil.which('git'):
        return None
    git = lambda *a: subprocess.run(['git', '-C', UP, *a], capture_output=True, text=True)
    # (In the public tree UP is a checkout of the decompilation, whose history says nothing of the port.)
    if git('cat-file', '-e', f'{made}:ios_port/scripts/make_xcode.py').returncode != 0:
        return None
    return [n for n in git('diff', '--name-only', made).stdout.split('\n') if n.startswith(MAKERS) and not n.startswith(NOT_MAKERS)]


def main():
    if FROM:
        for n in (*KEPT, f'{NAME}.xcodeproj/project.pbxproj', 'made_from.txt'):
            if not os.path.exists(f'{FROM}/{n}'):
                sys.exit(f'make_xcode: {FROM} is not a project made on Linux: {n} is not there')
        if 'with an add-on' in read(f'{FROM}/made_from.txt') and not ADDON:
            sys.exit(f'make_xcode: {FROM} has an add-on: a project without one is not made from it')
    elif os.path.exists(OUT):
        shutil.rmtree(OUT)
    S = f'{OUT}/Sources'
    ram = '#pragma clang section bss="__DATA,__nxram_b" data="__DATA,__nxram_d"\n'
    owners = {}
    # The game.
    for folder, files in (('Game', glob.glob(f'{UP}/src/*.c')), ('GameRuntime', glob.glob(f'{UP}/src/platform/*.c'))):
        for path in sorted(files):
            base = os.path.basename(path)
            if base in ('m4a_tables.c', 'data.c') or (folder == 'Game' and base == 'm4a.c'):
                continue
            text = read(path)
            head, own = wrap(text)
            for n in own:
                owners.setdefault(n, []).append(base)
            extra = '#include "ram_aliases.h"\n' if folder == 'Game' and base == 'main.c' else ''
            # (Apple's assembler has no .bss.code; nothing runs from there.)
            text = text.replace('__attribute__((section(".bss.code")))', '')
            write(f'{S}/{folder}/{base}', ram + head + extra + f'#line 1 "{base}"\n' + text)
    for path in sorted(glob.glob(f'{SP}/bridge/*.c')):
        text = read(path)
        head, own = wrap(text)
        # In the bridge every plain name is the wrapped one, but what an add-on puts itself around.
        for n in own:
            if ADDON and n in ADDON.WRAPPED:
                owners.setdefault(n, []).append(os.path.basename(path))
            else:
                head = head.replace(f' __real_{n}\n', f' __wrap_{n}\n')
        write(f'{S}/Bridge/{os.path.basename(path)}', head + f'#line 1 "{os.path.basename(path)}"\n' + text)
    missing = [n for n in WRAPPED if len(owners.get(n, [])) != 1]
    if missing:
        sys.exit(f'make_xcode: not defined once: {[(n, owners.get(n)) for n in missing]}')
    for h in glob.glob(f'{SP}/bridge/*.h'):
        copy(h, f'{S}/Bridge/{os.path.basename(h)}')
    # The port.
    skip = {'nx_gfx_dk.c', 'nx_http.c', 'nx_http_win.c', 'nx_audio_switch.c', 'nx_win.c', 'nx_sockets.c'}
    for path in sorted(glob.glob(f'{SP}/src/*')):
        if os.path.basename(path) not in skip:
            copy(path, f'{S}/Port/{os.path.basename(path)}')
    # mGBA's Game Boy core, and what makes a table of what it plays (gameboy.mk):
    # its files want defines of their own, given in each; and names of their own.
    M = f'{SP}/third_party/mgba'
    mk = read(f'{SP}/gameboy.mk')
    given = re.search(r'^MGBA_DEFS := (.*?)\$\(if', mk, re.M | re.S)[1].replace('\\\n', ' ').split() + ['-DHAVE_LOCALTIME_R', '-DHAVE_LOCALE', '-DHAVE_STRTOF_L', '-DHAVE_XLOCALE', '-DHAVE_STRLCPY']
    head = ''.join('#ifndef {0}\n#define {0} {1}\n#endif\n'.format(*(d[2:] + '=1').split('=')[:2]) for d in given)
    for path in sorted(glob.glob(f'{M}/src/**/*.c', recursive=True)) + [f'{M}/version.c']:
        name = os.path.relpath(path, M).removeprefix('src/').replace('/', '_')
        text = read(path)
        # (Files beside it, by their place under src.)
        here = os.path.dirname(path)
        text = re.sub(r'#include "([^"]+)"', lambda m: f'#include "{os.path.relpath(os.path.join(here, m[1]), M + "/src")}"'
                      if os.path.exists(os.path.join(here, m[1])) else m[0], text)
        write(f'{S}/GameBoy/mgba_{name}', head + f'#line 1 "{name}"\n' + text)
    copytree(f'{M}/include', f'{OUT}/Headers/ThirdParty/mgba')
    for path in glob.glob(f'{M}/src/**/*.h', recursive=True):
        copy(path, f'{OUT}/Headers/ThirdParty/mgba/' + os.path.relpath(path, f'{M}/src'))
    for n in ('gb_board', 'gb_physics', 'gb_cry'):
        text = read(f'{SP}/tools/gb_board/{n}.c')
        write(f'{S}/tools/gb_board/{n}.c', head.replace('#ifndef NDEBUG\n#define NDEBUG 1\n#endif\n', '') + f'#line 1 "{n}.c"\n' + text)
    for path in glob.glob(f'{SP}/tools/gb_board/*.h'):
        copy(path, f'{S}/tools/gb_board/{os.path.basename(path)}')
    for path in glob.glob(f'{UP}/ios_port/src/*'):
        copy(path, f'{S}/iPhone/{os.path.basename(path)}')
    # Headers.
    I = f'{OUT}/Headers'
    copytree(f'{UP}/include', f'{I}/Game')
    copytree(f'{SP}/include', f'{I}/Port')
    for p in glob.glob(f'{UP}/ios_port/include/*'):
        copy(p, f'{I}/iPhone/{os.path.basename(p)}')
    copy(f'{UP}/android_port/include/nx_android.h', f'{I}/iPhone/nx_android.h')
    copytree(f'{SP}/third_party/stb_vorbis', f'{I}/ThirdParty/stb_vorbis')
    taken() if FROM else generated(S)
    for n in ('NOTICE.md', 'MODELS.md', 'LICENSE-PORT.md', 'PROVENANCE.md'):
        copy(f'{UP}/{n}', f'{OUT}/Licences/{n}')
    copytree(f'{UP}/licenses', f'{OUT}/Licences/licenses')
    if ADDON:
        EXTRA.update(ADDON.add(sys.modules[__name__]))
    copy(f'{UP}/ios_port/README.md', f'{OUT}/README.md')
    project()
    if FROM:
        for folder in ('Sources', 'Headers', 'Licences', 'Generated', 'Resources'):
            for path in glob.glob(f'{OUT}/{folder}/**/*', recursive=True):
                if os.path.isfile(path) and os.path.normpath(path) not in WRITTEN:
                    os.remove(path)
                    CHANGED.append(f'{os.path.relpath(path, OUT)} (no longer there)')
        print(f'{len(CHANGED)} files changed' + ''.join(f'\n  {n}' for n in CHANGED[:20]) + ('\n  ...' if len(CHANGED) > 20 else ''))
        old = stale()
        if old is None:
            print('Whether the art, the texts or the shaders have changed since the project was made cannot be told here.')
        elif old:
            print('These may have changed what Linux generates. If they did, the project has to be made there again:\n  '
                  + '\n  '.join(old[:20]) + (f'\n  and {len(old) - 20} more' if len(old) > 20 else ''))


def icon(source):
    from PIL import Image
    folder = f'{OUT}/Resources/Assets.xcassets/AppIcon.appiconset'
    os.makedirs(folder)
    Image.open(source).convert('RGB').resize((1024, 1024), Image.LANCZOS).save(f'{folder}/icon.png')
    write(f'{folder}/Contents.json', '{"images":[{"filename":"icon.png","idiom":"universal","platform":"ios",'
          '"size":"1024x1024"}],"info":{"author":"xcode","version":1}}\n')
    write(f'{OUT}/Resources/Assets.xcassets/Contents.json', '{"info":{"author":"xcode","version":1}}\n')


PLIST = '''<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleDevelopmentRegion</key><string>en</string>
	<key>CFBundleLocalizations</key>
	<array>
@LANGUAGES@
	</array>
	<key>CFBundleDisplayName</key><string>Poké Pinball</string>
	<key>CFBundleExecutable</key><string>$(EXECUTABLE_NAME)</string>
	<key>CFBundleIdentifier</key><string>$(PRODUCT_BUNDLE_IDENTIFIER)</string>
	<key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
	<key>CFBundleName</key><string>$(PRODUCT_NAME)</string>
	<key>CFBundlePackageType</key><string>APPL</string>
	<key>CFBundleShortVersionString</key><string>$(MARKETING_VERSION)</string>
	<key>CFBundleVersion</key><string>$(CURRENT_PROJECT_VERSION)</string>
	<key>LSRequiresIPhoneOS</key><true/>
	<key>LSApplicationCategoryType</key><string>public.app-category.games</string>
	<key>GCSupportsControllerUserInteraction</key><true/>
	<key>UIApplicationSceneManifest</key>
	<dict>
		<key>UIApplicationSupportsMultipleScenes</key><false/>
		<key>UISceneConfigurations</key>
		<dict>
			<key>UIWindowSceneSessionRoleApplication</key>
			<array>
				<dict>
					<key>UISceneConfigurationName</key><string>Game</string>
					<key>UISceneDelegateClassName</key><string>NXSceneDelegate</string>
				</dict>
			</array>
		</dict>
	</dict>
	<key>UILaunchScreen</key><dict/>
	<key>UIStatusBarHidden</key><true/>
	<key>UIFileSharingEnabled</key><true/>
	<key>LSSupportsOpeningDocumentsInPlace</key><true/>
	<key>UIRequiredDeviceCapabilities</key><array><string>arm64</string></array>
	<key>UISupportedInterfaceOrientations</key>
	<array>
		<string>UIInterfaceOrientationPortrait</string>
		<string>UIInterfaceOrientationLandscapeLeft</string>
		<string>UIInterfaceOrientationLandscapeRight</string>
		<string>UIInterfaceOrientationPortraitUpsideDown</string>
	</array>
</dict>
</plist>
'''


def project():
    # The game provides its own translations, without .lproj folders.
    codes = re.findall(r'^([a-zA-Z-]+)\s+(?:metric|imperial)\s', read(f'{SP}/texts/languages.txt'), re.M)
    languages = ['zh-Hans' if code == 'zh-CN' else code for code in codes]
    regions = ', '.join(f'"{code}"' for code in languages)
    write(f'{OUT}/Info.plist', PLIST.replace('@LANGUAGES@', '\n'.join(f'\t\t<string>{c}</string>' for c in languages)))
    # What was chosen in Xcode, in a project that is made again: who signs, and the app's identifier.
    old = next((read(p) for p in (f'{d}/{NAME}.xcodeproj/project.pbxproj' for d in (OUT, FROM)) if os.path.exists(p)), '') if FROM else ''
    team, bundle = (re.search(rf'\b{n} = ("[^"]*"|[^;"]+);', old) for n in ('DEVELOPMENT_TEAM', 'PRODUCT_BUNDLE_IDENTIFIER'))
    def uid(name):
        return hashlib.md5(name.encode()).hexdigest()[:24].upper()
    names = ['project', 'target', 'main', 'products', 'app', 'plist', 'sources', 'frameworks', 'resources',
             'pconf', 'tconf', 'pdebug', 'prelease', 'tdebug', 'trelease', 'gs', 'gr', 'gh', 'gg', 'gl']
    U = {n: uid(n) for n in names}
    fw = ['UIKit', 'OpenGLES', 'QuartzCore', 'AVFoundation', 'AudioToolbox', 'CoreHaptics', 'GameController',
          'UniformTypeIdentifiers', 'Foundation', 'CoreGraphics']
    flags = ['"-iquote$(SRCROOT)/Headers/Game"', '"-iquote$(SRCROOT)/Headers/Game/platform"',
             '-fsigned-char', '-fwrapv', '-fno-strict-aliasing', '-w',
             '-Wno-error=int-conversion', '-Wno-error=incompatible-pointer-types', '-Wno-error=incompatible-function-pointer-types',
             # (Not implicit functions: one that gives a pointer would come cut to 32 bits.)
             '-Wno-error=implicit-int', '-Wno-error=return-type',
             '-Wno-error=return-mismatch']
    lst = lambda xs, ind: '(\n' + ''.join(f'{ind}\t{q(x)},\n' for x in xs) + f'{ind})'
    def q(s):
        return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'
    common = {
        'ALWAYS_SEARCH_USER_PATHS': 'NO', 'SDKROOT': 'iphoneos', 'IPHONEOS_DEPLOYMENT_TARGET': '17.0',
        'CLANG_ENABLE_MODULES': 'YES', 'CLANG_ENABLE_OBJC_ARC': 'YES', 'GCC_C_LANGUAGE_STANDARD': 'gnu11',
        'SWIFT_VERSION': '5.0', 'TARGETED_DEVICE_FAMILY': '"1,2"', 'ENABLE_USER_SCRIPT_SANDBOXING': 'YES',
        'GCC_WARN_INHIBIT_ALL_WARNINGS': 'YES', 'CLANG_ENABLE_EXPLICIT_MODULES': 'NO', 'COMPILER_INDEX_STORE_ENABLE': 'NO',
        'ENABLE_STRICT_OBJC_MSGSEND': 'YES', 'GCC_NO_COMMON_BLOCKS': 'YES', 'DEBUG_INFORMATION_FORMAT': 'dwarf',
    }
    target = {
        'ASSETCATALOG_COMPILER_APPICON_NAME': 'AppIcon', 'CODE_SIGN_STYLE': 'Automatic', 'INFOPLIST_FILE': 'Info.plist',
        'GENERATE_INFOPLIST_FILE': 'NO', 'MARKETING_VERSION': VERSION, 'CURRENT_PROJECT_VERSION': '1',
        'PRODUCT_BUNDLE_IDENTIFIER': os.environ.get('IOS_BUNDLE_ID') or (bundle[1] if bundle else 'com.example.pokepinball'), 'PRODUCT_NAME': 'PokePinball',
        'SWIFT_OBJC_BRIDGING_HEADER': 'Headers/iPhone/NxBridge.h', 'DEAD_CODE_STRIPPING': 'YES', 'ENABLE_BITCODE': 'NO',
        'SUPPORTED_PLATFORMS': '"iphoneos iphonesimulator"', 'SUPPORTS_MACCATALYST': 'NO', 'ENABLE_TESTABILITY': 'NO',
        'LD_RUNPATH_SEARCH_PATHS': '"$(inherited) @executable_path/Frameworks"',
        'HEADER_SEARCH_PATHS': lst(['"$(SRCROOT)/Headers/iPhone"', '"$(SRCROOT)/Headers/Port"', '"$(SRCROOT)/Generated"',
                                    '"$(SRCROOT)/Headers/ThirdParty/stb_vorbis"',
                                    '"$(SRCROOT)/Headers/ThirdParty/mgba"'] + EXTRA['headers'], '\t\t\t\t'),
        'OTHER_CFLAGS': lst(flags, '\t\t\t\t'),
        'GCC_PREPROCESSOR_DEFINITIONS': lst(['PORTABLE=1', 'PLATFORM_SWITCH=1', 'ROM_IMPORT=1', 'NX_PHONE=1', 'NX_IOS=1',
                                             'NX_GLES=1', 'NX_ES30=1', 'NX_MUSIC_STB=1', 'GLES_SILENCE_DEPRECATION=1'] + EXTRA['defines'], '\t\t\t\t'),
        'OTHER_LDFLAGS': lst(['-lz'] + sum((['-framework', f] for f in fw), []) + EXTRA['ldflags'], '\t\t\t\t'),
        # The game's arithmetic and its renderer want this in Debug too.
        'GCC_OPTIMIZATION_LEVEL': '2',
    }
    if team:
        target['DEVELOPMENT_TEAM'] = team[1]
    def conf(u, name, d):
        return (f'\t\t{u} /* {name} */ = {{\n\t\t\tisa = XCBuildConfiguration;\n\t\t\tbuildSettings = {{\n'
                + ''.join(f'\t\t\t\t{k} = {v};\n' for k, v in sorted(d.items())) + f'\t\t\t}};\n\t\t\tname = {name};\n\t\t}};\n')
    groups = [('gs', 'Sources'), ('gr', 'Resources')]
    refs = [('gh', 'Headers'), ('gg', 'Generated'), ('gl', 'Licences')]
    t = '// !$*UTF8*$!\n{\n\tarchiveVersion = 1;\n\tclasses = {\n\t};\n\tobjectVersion = 77;\n\tobjects = {\n\n'
    t += f'\t\t{U["app"]} = {{isa = PBXFileReference; explicitFileType = wrapper.application; includeInIndex = 0; path = PokePinball.app; sourceTree = BUILT_PRODUCTS_DIR; }};\n'
    t += f'\t\t{U["plist"]} = {{isa = PBXFileReference; lastKnownFileType = text.plist.xml; path = Info.plist; sourceTree = "<group>"; }};\n'
    for k, p in refs:
        t += f'\t\t{U[k]} = {{isa = PBXFileReference; lastKnownFileType = folder; path = {p}; sourceTree = "<group>"; }};\n'
    for k, p in groups:
        t += f'\t\t{U[k]} = {{isa = PBXFileSystemSynchronizedRootGroup; path = {p}; sourceTree = "<group>"; }};\n'
    for k, isa in (('frameworks', 'PBXFrameworksBuildPhase'), ('sources', 'PBXSourcesBuildPhase'), ('resources', 'PBXResourcesBuildPhase')):
        t += f'\t\t{U[k]} = {{isa = {isa}; buildActionMask = 2147483647; files = ( ); runOnlyForDeploymentPostprocessing = 0; }};\n'
    t += f'\t\t{U["main"]} = {{isa = PBXGroup; children = ({", ".join(U[k] for k, _ in groups + refs)}, {U["plist"]}, {U["products"]}, ); sourceTree = "<group>"; }};\n'
    t += f'\t\t{U["products"]} = {{isa = PBXGroup; children = ({U["app"]}, ); name = Products; sourceTree = "<group>"; }};\n'
    t += (f'\t\t{U["target"]} = {{isa = PBXNativeTarget; buildConfigurationList = {U["tconf"]}; buildPhases = ({U["sources"]}, {U["frameworks"]}, {U["resources"]}, ); '
          f'buildRules = ( ); dependencies = ( ); fileSystemSynchronizedGroups = ({U["gs"]}, {U["gr"]}, ); name = PokePinball; '
          f'productName = PokePinball; productReference = {U["app"]}; productType = "com.apple.product-type.application"; }};\n')
    t += (f'\t\t{U["project"]} = {{isa = PBXProject; attributes = {{BuildIndependentTargetsInParallel = 1; LastUpgradeCheck = 2730; }}; '
          f'buildConfigurationList = {U["pconf"]}; developmentRegion = en; hasScannedForEncodings = 0; knownRegions = ({regions}, Base, ); '
          f'mainGroup = {U["main"]}; minimizedProjectReferenceProxies = 1; preferredProjectObjectVersion = 77; productRefGroup = {U["products"]}; projectDirPath = ""; projectRoot = ""; targets = ({U["target"]}, ); }};\n')
    t += conf(U['pdebug'], 'Debug', dict(common, ONLY_ACTIVE_ARCH='YES'))
    t += conf(U['prelease'], 'Release', dict(common, VALIDATE_PRODUCT='YES', SWIFT_COMPILATION_MODE='wholemodule'))
    t += conf(U['tdebug'], 'Debug', target) + conf(U['trelease'], 'Release', target)
    for k, a, b in (('pconf', 'pdebug', 'prelease'), ('tconf', 'tdebug', 'trelease')):
        t += f'\t\t{U[k]} = {{isa = XCConfigurationList; buildConfigurations = ({U[a]}, {U[b]}, ); defaultConfigurationIsVisible = 0; defaultConfigurationName = Release; }};\n'
    t += f'\t}};\n\trootObject = {U["project"]};\n}}\n'
    write(f'{OUT}/{NAME}.xcodeproj/project.pbxproj', t)
    write(f'{OUT}/{NAME}.xcodeproj/xcshareddata/xcschemes/PokePinball.xcscheme', f'''<?xml version="1.0" encoding="UTF-8"?>
<Scheme LastUpgradeVersion = "2730" version = "1.7">
   <BuildAction parallelizeBuildables = "YES" buildImplicitDependencies = "YES">
      <BuildActionEntries>
         <BuildActionEntry buildForTesting = "YES" buildForRunning = "YES" buildForProfiling = "YES" buildForArchiving = "YES" buildForAnalyzing = "YES">
            <BuildableReference BuildableIdentifier = "primary" BlueprintIdentifier = "{U['target']}" BuildableName = "PokePinball.app" BlueprintName = "PokePinball" ReferencedContainer = "container:{NAME}.xcodeproj"/>
         </BuildActionEntry>
      </BuildActionEntries>
   </BuildAction>
   <LaunchAction buildConfiguration = "Release" selectedDebuggerIdentifier = "Xcode.DebuggerFoundation.Debugger.LLDB" selectedLauncherIdentifier = "Xcode.DebuggerFoundation.Launcher.LLDB" launchStyle = "0" useCustomWorkingDirectory = "NO" ignoresPersistentStateOnLaunch = "NO" debugDocumentVersioning = "YES" debugServiceExtension = "internal" allowLocationSimulation = "YES">
      <BuildableProductRunnable runnableDebuggingMode = "0">
         <BuildableReference BuildableIdentifier = "primary" BlueprintIdentifier = "{U['target']}" BuildableName = "PokePinball.app" BlueprintName = "PokePinball" ReferencedContainer = "container:{NAME}.xcodeproj"/>
      </BuildableProductRunnable>
   </LaunchAction>
   <ArchiveAction buildConfiguration = "Release" revealArchiveInOrganizer = "YES"/>
</Scheme>
''')


main()
