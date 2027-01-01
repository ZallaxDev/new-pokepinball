/* Test real settings load/save/migration and overrides with a temporary folder. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "nx_platform.h"
#include "nx_settings.h"

static const char *dataDir;

const char *NxPlatform_DataDir(void) { return dataDir; }
int FeText_FindLanguage(const char *code) { (void)code; return 0; }
void NxPlatform_SystemLanguage(char *code, size_t size) { snprintf(code, size, "en"); }
void NxLog_Write(int channel, const char *fmt, ...) { (void)channel; (void)fmt; }

int main(int argc, char **argv)
{
    char path[1024];
    FILE *f;
    NxSettings defaults;
    assert(argc == 2);
    dataDir = argv[1];
    snprintf(path, sizeof(path), "%s/settings.txt", dataDir);
    remove(path);
    NxSettings_Defaults(&defaults);
    NxSettings_Load();
    assert(gNxSettings.volume == 100 && gNxSettings.zoom == defaults.zoom);
    assert(gNxSettings.touch == defaults.touch && gNxSettings.antialias == defaults.antialias);

    gNxSettings.volume = 34;
    gNxSettings.zoom = 110;
    gNxSettings.bonusZoom = 120;
    gNxSettings.language = 1;
    NxSettings_MarkChanged();
    NxSettings_Save();
    NxSettings_Load();
    assert(gNxSettings.volume == 34 && gNxSettings.zoom == 110 && gNxSettings.bonusZoom == 120);
    assert(gNxSettings.language == 1);

    f = fopen(path, "w");
    assert(f);
    fputs("pitch 37\nlook -25\nvolume 101\nresolution -1\nunknown_future_key 13\n", f);
    fclose(f);
    NxSettings_Load();
    assert(gNxSettings.volume == defaults.volume);
    assert(gNxSettings.resolution == defaults.resolution || gNxSettings.resolution == NX_RES_AUTO);
    assert(gNxSettings.pitch == 37 && gNxSettings.bonusPitch == 37);
    assert(gNxSettings.look == -25 && gNxSettings.bonusLook == -25);
    assert(!NxSettings_Override("volume", -1));
    assert(!NxSettings_Override("volume", 101));
    assert(!NxSettings_Override("unknown_future_key", 2));
    assert(NxSettings_Override("volume", 77) && gNxSettings.volume == 77);
    NxSettings_Save(); /* command-line override must not overwrite the user's file */
    f = fopen(path, "r");
    assert(f);
    char saved[256];
    size_t n = fread(saved, 1, sizeof(saved) - 1, f);
    saved[n] = 0;
    fclose(f);
    assert(strstr(saved, "volume 101") && !strstr(saved, "volume 77"));
    puts("Settings defaults, persistence, old-file migration and nonpersistent overrides passed");
    return 0;
}
