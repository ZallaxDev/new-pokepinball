/*
 * macOS services for the shared platform code (macos_port/include/nx_macos.h).
 * Built with ARC for macOS 11 and later; SDL runs the game on the main thread,
 * so AppKit is used from there. Public API only.
 */
#import <Cocoa/Cocoa.h>

#include <SDL.h>
#include <SDL_syswm.h>

#include "nx_macos.h"

/* The panel while it is open. */
static NSOpenPanel *sPanel;

static NSWindow *WindowOf(SDL_Window *window)
{
    SDL_SysWMinfo info;

    SDL_VERSION(&info.version);
    if (window == NULL || !SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_COCOA)
        return nil;
    return info.info.cocoa.window;
}

void NxMacos_PickFile(SDL_Window *window, const char *message, const char *prompt, const char *folder,
                      void (*done)(const char *path))
{
    @autoreleasepool
    {
        NSOpenPanel *panel = [NSOpenPanel openPanel];
        NSWindow *parent = WindowOf(window);
        NSString *start = folder != NULL && folder[0] != 0 ? [NSString stringWithUTF8String:folder] : nil;
        void (^chosen)(NSModalResponse) = ^(NSModalResponse response) {
            NSString *path = response == NSModalResponseOK ? panel.URL.path : nil;

            if (sPanel == panel)
                sPanel = nil;
            done(path.fileSystemRepresentation);
        };

        /* (No file types: one that some other program claims, .gba among them,
         * must not grey out the player's ROM, or the .zip it comes in.) */
        panel.canChooseFiles = YES;
        panel.canChooseDirectories = NO;
        panel.allowsMultipleSelection = NO;
        panel.message = [NSString stringWithUTF8String:message];
        panel.prompt = [NSString stringWithUTF8String:prompt];
        if (start != nil)
            panel.directoryURL = [NSURL fileURLWithPath:start isDirectory:YES];
        sPanel = panel;
        if (parent != nil)
            [panel beginSheetModalForWindow:parent completionHandler:chosen];
        else
            [panel beginWithCompletionHandler:chosen];
    }
}

void NxMacos_PickCancel(void)
{
    [sPanel cancel:nil];
}

/* ── Full screen ──────────────────────────────────────────────────────── */

static int sFullScreen = -1;

static void Watch(NSNotificationName name, int fullScreen)
{
    [NSNotificationCenter.defaultCenter addObserverForName:name
                                                    object:nil
                                                     queue:nil
                                                usingBlock:^(NSNotification *note) {
                                                    (void)note;
                                                    sFullScreen = fullScreen;
                                                }];
}

int NxMacos_FullScreenChanged(void)
{
    static BOOL watching;
    const int changed = sFullScreen;

    if (!watching)
    {
        watching = YES;
        Watch(NSWindowDidEnterFullScreenNotification, 1);
        Watch(NSWindowDidExitFullScreenNotification, 0);
    }
    sFullScreen = -1;
    return changed;
}
