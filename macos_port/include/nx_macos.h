#ifndef NX_MACOS_H
#define NX_MACOS_H
/*
 * macOS services for the shared platform code (switch_port/src, under
 * NX_MACOS): macos_port/src/nx_macos.m. Platform side only: no game headers.
 * All are called on the main thread, the game's.
 */
struct SDL_Window;

/* The system's open panel: a sheet of the window (a panel of its own with
 * none), the message over the files and the prompt on its button, starting in
 * folder ("" or NULL: where the system puts it). One file, of any name.
 * Returns at once: done is called later on the main thread, as the events are
 * read, with the file chosen or NULL. */
void NxMacos_PickFile(struct SDL_Window *window, const char *message, const char *prompt, const char *folder,
                      void (*done)(const char *path));
/* Closes the panel if it is open (done is called with NULL). */
void NxMacos_PickCancel(void);

/* The window entered (1) or left (0) full screen since the last call, by its
 * green button or the Window menu, which leave SDL's flags as they were; -1:
 * neither. The first call starts watching. */
int NxMacos_FullScreenChanged(void);

#endif
