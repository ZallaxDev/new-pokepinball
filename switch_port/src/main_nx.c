#include "nx_platform.h"
#include "nx_update.h"
#if defined(__ANDROID__) || defined(_WIN32)
/* main is SDL_main there, called by SDL's Java activity (Android) or by
 * SDL2main's WinMain, with the arguments in UTF-8 (Windows) */
#include <SDL_main.h>
#endif

/* bridge/nx_game_bridge.c: runs AgbMain until the application must quit. */
void NxGame_Run(void);

int main(int argc, char **argv)
{
    NxPlatform_SetArgs(argc, argv);
    if (!NxPlatform_Init())
        NxPlatform_Fatal("platform initialization failed");
    NxGame_Run();
    NxPlatform_Shutdown();
#ifdef ROM_IMPORT
    NxUpdate_Relaunch(); /* as its new version, if there is one */
#endif
    return 0;
}
