#!/usr/bin/env python3
"""The Xcode project of the iPhone's build, whole: open it and run.

  make_xcode.py UPSTREAM DATA_DIR OUT

UPSTREAM is build/upstream with the host build made (PHONE=1), DATA_DIR the
game's data as Mach-O assembly without the ROM's bytes (elf2macho.py). What
GNU's linker does for the other builds is done here in the sources:

- --wrap=NAME: each file is given #defines, NAME as __real_NAME in the one that
  defines it and as __wrap_NAME in those that call it;
- the game's own memory (scripts/game_ram.py's table): its variables go to
  two sections of their own, whose ends the linker names.
"""
import glob, hashlib, os, re, shutil, subprocess, sys

UP, DATA, OUT = (os.path.abspath(p) for p in sys.argv[1:4])
SP = f'{UP}/switch_port'
GEN = f'{SP}/build/host-import-phone'
WRAPPED = ('m4aSongNumStart m4aSongNumStartOrChange m4aSongNumStartOrContinue m4aSongNumStop m4aSongNumContinue '
           'm4aMPlayAllStop m4aMPlayAllContinue m4aMPlayStop m4aMPlayContinue m4aMPlayFadeOut m4aMPlayFadeOutTemporarily '
           'm4aMPlayFadeIn m4aMPlayImmInit m4aMPlayTempoControl m4aMPlayVolumeControl m4aMPlayPitchControl '
           'm4aMPlayPanpotControl MPlayStart MPlayContinue MPlayFadeOut SetPokemonCryTone PlayRumble '
           'UpdateRubyBoardAnimations UpdateSapphireBoardAnimations LoadSpriteSets').split()
NAME = 'NewPokePinball'
VERSION = re.search(r'^GAME_VERSION\s*[:?]?=\s*(\S+)', open(f'{SP}/product.mk').read(), re.M)[1]


def read(p):
    return open(p, encoding='utf-8', errors='surrogateescape').read()


def write(p, text):
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, 'w', encoding='utf-8', errors='surrogateescape') as f:
        f.write(text)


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
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copyfile(src, dst)


def main():
    if os.path.exists(OUT):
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
    missing = [n for n in WRAPPED if len(owners.get(n, [])) != 1]
    if missing:
        sys.exit(f'make_xcode: not defined once: {[(n, owners.get(n)) for n in missing]}')
    for path in sorted(glob.glob(f'{SP}/bridge/*.c')):
        text = read(path)
        head, _ = wrap(text)
        # In the bridge every plain name is the wrapped one.
        head = head.replace(' __real_', ' __wrap_')
        write(f'{S}/Bridge/{os.path.basename(path)}', head + f'#line 1 "{os.path.basename(path)}"\n' + text)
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
    shutil.copytree(f'{M}/include', f'{OUT}/Headers/ThirdParty/mgba')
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
    shutil.copytree(f'{UP}/include', f'{I}/Game')
    shutil.copytree(f'{SP}/include', f'{I}/Port')
    for p in glob.glob(f'{UP}/ios_port/include/*'):
        copy(p, f'{I}/iPhone/{os.path.basename(p)}')
    copy(f'{UP}/android_port/include/nx_android.h', f'{I}/iPhone/nx_android.h')
    shutil.copytree(f'{SP}/third_party/stb_vorbis', f'{I}/ThirdParty/stb_vorbis')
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
        copy(p, f'{S}/Data/{os.path.basename(p)}')
    bss = ['/* sym_bss.txt\'s buffers, in the original\'s order (code runs from one into the next). */',
           '\t.section __DATA,__nxram_b', '\t.p2align 5']
    for line in read(f'{GEN}/ram_bss.s').splitlines()[3:]:
        line = re.sub(r'\.global (\w+)', r'.globl _\1', line)
        bss.append(re.sub(r'^(\w+):', r'_\1:', line))
    write(f'{S}/Data/ram_bss.s', '\n'.join(bss) + '\n')
    write(f'{S}/iPhone/nx_game_ram.c', '''/* The game's own memory, whole, for an import to put back after playing it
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
    for n in ('NOTICE.md', 'MODELS.md', 'LICENSE-PORT.md', 'PROVENANCE.md'):
        copy(f'{UP}/{n}', f'{OUT}/Licences/{n}')
    shutil.copytree(f'{UP}/licenses', f'{OUT}/Licences/licenses')
    icon(f'{SP}/icon/icon.jpg')
    copy(f'{UP}/ios_port/README.md', f'{OUT}/README.md')
    project()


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
    write(f'{OUT}/Info.plist', PLIST)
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
             '-Wno-error=implicit-function-declaration', '-Wno-error=implicit-int', '-Wno-error=return-type',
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
        'PRODUCT_BUNDLE_IDENTIFIER': os.environ.get('IOS_BUNDLE_ID', 'com.example.newpokepinball'), 'PRODUCT_NAME': 'PokePinball',
        'SWIFT_OBJC_BRIDGING_HEADER': 'Headers/iPhone/NxBridge.h', 'DEAD_CODE_STRIPPING': 'YES', 'ENABLE_BITCODE': 'NO',
        'SUPPORTED_PLATFORMS': '"iphoneos iphonesimulator"', 'SUPPORTS_MACCATALYST': 'NO', 'ENABLE_TESTABILITY': 'NO',
        'LD_RUNPATH_SEARCH_PATHS': '"$(inherited) @executable_path/Frameworks"',
        'HEADER_SEARCH_PATHS': lst(['"$(SRCROOT)/Headers/iPhone"', '"$(SRCROOT)/Headers/Port"', '"$(SRCROOT)/Generated"',
                                    '"$(SRCROOT)/Headers/ThirdParty/stb_vorbis"',
                                    '"$(SRCROOT)/Headers/ThirdParty/mgba"'], '\t\t\t\t'),
        'OTHER_CFLAGS': lst(flags, '\t\t\t\t'),
        'GCC_PREPROCESSOR_DEFINITIONS': lst(['PORTABLE=1', 'PLATFORM_SWITCH=1', 'ROM_IMPORT=1', 'NX_PHONE=1', 'NX_IOS=1',
                                             'NX_GLES=1', 'NX_ES30=1', 'NX_MUSIC_STB=1', 'GLES_SILENCE_DEPRECATION=1'], '\t\t\t\t'),
        'OTHER_LDFLAGS': lst(['-lz'] + sum((['-framework', f] for f in fw), []), '\t\t\t\t'),
        # The game's arithmetic and its renderer want this in Debug too.
        'GCC_OPTIMIZATION_LEVEL': '2',
    }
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
          f'buildConfigurationList = {U["pconf"]}; developmentRegion = en; hasScannedForEncodings = 0; knownRegions = (en, Base, ); '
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
