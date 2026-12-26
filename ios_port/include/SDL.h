#ifndef NX_SDL_IOS_H
#define NX_SDL_IOS_H
/*
 * What the game uses of SDL2, for iOS (src/sdl_ios.m): SDL2 itself has no
 * scenes, without which an app built with the iOS 27 SDK does not start. The
 * names and values are SDL2's, so that the shared code is the same on every
 * platform. Not a replacement for SDL: only what is here works.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t Uint8;
typedef int16_t Sint16;
typedef uint16_t Uint16;
typedef int32_t Sint32;
typedef uint32_t Uint32;
typedef int64_t Sint64;
typedef uint64_t Uint64;

#define SDL_main NxIos_GameMain
extern int SDL_main(int argc, char **argv);

#define SDL_VERSION_ATLEAST(X, Y, Z) ((X) * 10000 + (Y) * 100 + (Z) <= 23000)

/* ── Start, errors, hints, time ── */
#define SDL_INIT_AUDIO 0x10u
#define SDL_INIT_VIDEO 0x20u
#define SDL_INIT_GAMECONTROLLER 0x2000u
#define SDL_INIT_EVENTS 0x4000u
int SDL_Init(Uint32 flags);
void SDL_Quit(void);
const char *SDL_GetError(void);
#define SDL_SetHint(name, value) ((void)0)
void SDL_free(void *p);
Uint32 SDL_GetTicks(void);
#define SDL_TICKS_PASSED(A, B) ((Sint32)((B) - (A)) <= 0)
Uint64 SDL_GetPerformanceCounter(void);
Uint64 SDL_GetPerformanceFrequency(void);
void SDL_Delay(Uint32 ms);
int SDL_OpenURL(const char *url);

/* ── The window and OpenGL ES ── */
typedef struct SDL_Window SDL_Window;
typedef void *SDL_GLContext;
typedef struct
{
    Uint32 format;
    int w, h, refresh_rate;
    void *driverdata;
} SDL_DisplayMode;
#define SDL_WINDOWPOS_CENTERED 0x2FFF0000
#define SDL_WINDOW_OPENGL 0x2u
#define SDL_WINDOW_HIDDEN 0x8u
#define SDL_WINDOW_RESIZABLE 0x20u
#define SDL_WINDOW_FULLSCREEN_DESKTOP 0x1001u
#define SDL_WINDOW_ALLOW_HIGHDPI 0x2000u
#define SDL_GL_SetAttribute(attribute, value) ((void)0)
SDL_Window *SDL_CreateWindow(const char *title, int x, int y, int w, int h, Uint32 flags);
void SDL_DestroyWindow(SDL_Window *window);
void SDL_GetWindowSize(SDL_Window *window, int *w, int *h);
int SDL_GetWindowDisplayMode(SDL_Window *window, SDL_DisplayMode *mode);
int SDL_GetWindowDisplayIndex(SDL_Window *window);
int SDL_GetNumDisplayModes(int display);
int SDL_GetDisplayMode(int display, int index, SDL_DisplayMode *mode);
SDL_GLContext SDL_GL_CreateContext(SDL_Window *window);
void SDL_GL_DeleteContext(SDL_GLContext context);
void SDL_GL_GetDrawableSize(SDL_Window *window, int *w, int *h);
int SDL_GL_SetSwapInterval(int interval);
void SDL_GL_SwapWindow(SDL_Window *window);
#define SDL_MESSAGEBOX_ERROR 0x10u
int SDL_ShowSimpleMessageBox(Uint32 flags, const char *title, const char *message, SDL_Window *window);

/* ── Events ── */
enum
{
    SDL_QUIT = 0x100,
    SDL_APP_WILLENTERBACKGROUND = 0x103,
    SDL_APP_DIDENTERFOREGROUND = 0x106,
    SDL_KEYDOWN = 0x300,
    SDL_KEYUP = 0x301,
    SDL_MOUSEMOTION = 0x400,
    SDL_MOUSEBUTTONDOWN = 0x401,
    SDL_MOUSEBUTTONUP = 0x402,
    SDL_MOUSEWHEEL = 0x403,
    SDL_CONTROLLERAXISMOTION = 0x650,
    SDL_CONTROLLERBUTTONDOWN = 0x651,
    SDL_CONTROLLERBUTTONUP = 0x652,
    SDL_CONTROLLERDEVICEADDED = 0x653,
    SDL_CONTROLLERDEVICEREMOVED = 0x654,
    SDL_FINGERDOWN = 0x700,
    SDL_FINGERUP = 0x701,
    SDL_FINGERMOTION = 0x702,
    SDL_DROPFILE = 0x1000,
};
#define SDL_BUTTON_LEFT 1

/* (USB HID usages: UIKey's too.) */
typedef enum
{
    SDL_SCANCODE_UNKNOWN = 0,
    SDL_SCANCODE_A = 4, SDL_SCANCODE_E = 8, SDL_SCANCODE_F = 9, SDL_SCANCODE_Q = 20, SDL_SCANCODE_R = 21,
    SDL_SCANCODE_S = 22, SDL_SCANCODE_W = 26, SDL_SCANCODE_X = 27, SDL_SCANCODE_Z = 29,
    SDL_SCANCODE_RETURN = 40, SDL_SCANCODE_ESCAPE = 41, SDL_SCANCODE_BACKSPACE = 42, SDL_SCANCODE_TAB = 43,
    SDL_SCANCODE_SLASH = 56, SDL_SCANCODE_F11 = 68,
    SDL_SCANCODE_RIGHT = 79, SDL_SCANCODE_LEFT = 80, SDL_SCANCODE_DOWN = 81, SDL_SCANCODE_UP = 82,
    SDL_SCANCODE_LSHIFT = 225, SDL_SCANCODE_RSHIFT = 229,
    SDL_SCANCODE_AC_BACK = 270,
    SDL_NUM_SCANCODES = 512
} SDL_Scancode;
/* (Only a test script's keys are asked for by name.) */
static inline SDL_Scancode SDL_GetScancodeFromName(const char *name) { (void)name; return SDL_SCANCODE_UNKNOWN; }
typedef Sint32 SDL_Keycode;
typedef struct
{
    SDL_Scancode scancode;
    SDL_Keycode sym;
    Uint16 mod;
} SDL_Keysym;
typedef Sint32 SDL_JoystickID;
typedef Sint64 SDL_TouchID;
typedef Sint64 SDL_FingerID;

typedef struct { Uint32 type, timestamp, windowID; Uint8 state, repeat; SDL_Keysym keysym; } SDL_KeyboardEvent;
typedef struct { Uint32 type, timestamp; Sint32 x, y; } SDL_MouseMotionEvent;
typedef struct { Uint32 type, timestamp; Uint8 button; Sint32 x, y; } SDL_MouseButtonEvent;
typedef struct { Uint32 type, timestamp; Sint32 x, y; float preciseX, preciseY; } SDL_MouseWheelEvent;
typedef struct { Uint32 type, timestamp; SDL_JoystickID which; Uint8 axis; Sint16 value; } SDL_ControllerAxisEvent;
typedef struct { Uint32 type, timestamp; SDL_JoystickID which; Uint8 button, state; } SDL_ControllerButtonEvent;
typedef struct { Uint32 type, timestamp; Sint32 which; } SDL_ControllerDeviceEvent;
typedef struct { Uint32 type, timestamp; SDL_TouchID touchId; SDL_FingerID fingerId; float x, y, dx, dy, pressure; } SDL_TouchFingerEvent;
typedef struct { Uint32 type, timestamp; char *file; } SDL_DropEvent;
typedef union
{
    Uint32 type;
    SDL_KeyboardEvent key;
    SDL_MouseMotionEvent motion;
    SDL_MouseButtonEvent button;
    SDL_MouseWheelEvent wheel;
    SDL_ControllerAxisEvent caxis;
    SDL_ControllerButtonEvent cbutton;
    SDL_ControllerDeviceEvent cdevice;
    SDL_TouchFingerEvent tfinger;
    SDL_DropEvent drop;
} SDL_Event;
int SDL_PollEvent(SDL_Event *event);
int SDL_PushEvent(SDL_Event *event);
const Uint8 *SDL_GetKeyboardState(int *count);
SDL_Keycode SDL_GetKeyFromScancode(SDL_Scancode code);
Uint32 SDL_GetMouseState(int *x, int *y);

/* ── Controllers ── */
typedef struct SDL_GameController SDL_GameController;
typedef struct SDL_GameController SDL_Joystick; /* (the same thing here) */
typedef enum
{
    SDL_CONTROLLER_BUTTON_INVALID = -1,
    SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y,
    SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_GUIDE, SDL_CONTROLLER_BUTTON_START,
    SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK,
    SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
    SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
    SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
    SDL_CONTROLLER_BUTTON_MAX = 21
} SDL_GameControllerButton;
typedef enum
{
    SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY, SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY,
    SDL_CONTROLLER_AXIS_TRIGGERLEFT, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, SDL_CONTROLLER_AXIS_MAX
} SDL_GameControllerAxis;
typedef enum
{
    SDL_CONTROLLER_TYPE_UNKNOWN = 0, SDL_CONTROLLER_TYPE_XBOX360, SDL_CONTROLLER_TYPE_XBOXONE, SDL_CONTROLLER_TYPE_PS3,
    SDL_CONTROLLER_TYPE_PS4, SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO, SDL_CONTROLLER_TYPE_VIRTUAL,
    SDL_CONTROLLER_TYPE_PS5, SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT = 11,
    SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT, SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR
} SDL_GameControllerType;
int SDL_NumJoysticks(void);
SDL_JoystickID SDL_JoystickGetDeviceInstanceID(int index);
SDL_JoystickID SDL_JoystickInstanceID(SDL_Joystick *joystick);
bool SDL_IsGameController(int index);
SDL_GameController *SDL_GameControllerOpen(int index);
void SDL_GameControllerClose(SDL_GameController *pad);
SDL_Joystick *SDL_GameControllerGetJoystick(SDL_GameController *pad);
const char *SDL_GameControllerName(SDL_GameController *pad);
Uint16 SDL_GameControllerGetVendor(SDL_GameController *pad);
Uint16 SDL_GameControllerGetProduct(SDL_GameController *pad);
SDL_GameControllerType SDL_GameControllerGetType(SDL_GameController *pad);
Uint8 SDL_GameControllerGetButton(SDL_GameController *pad, SDL_GameControllerButton button);
Sint16 SDL_GameControllerGetAxis(SDL_GameController *pad, SDL_GameControllerAxis axis);
int SDL_GameControllerRumble(SDL_GameController *pad, Uint16 low, Uint16 high, Uint32 ms);
int SDL_GameControllerHasRumble(SDL_GameController *pad);

/* ── Sound: one device, fed by a queue ── */
typedef Uint32 SDL_AudioDeviceID;
typedef struct
{
    int freq;
    Uint16 format;
    Uint8 channels, silence;
    Uint16 samples, padding;
    Uint32 size;
    void *callback, *userdata;
} SDL_AudioSpec;
#define AUDIO_S16SYS 0x8010
#define SDL_AUDIO_ALLOW_FREQUENCY_CHANGE 1
SDL_AudioDeviceID SDL_OpenAudioDevice(const char *device, int capture, const SDL_AudioSpec *want, SDL_AudioSpec *have,
                                      int allowed);
void SDL_CloseAudioDevice(SDL_AudioDeviceID device);
void SDL_PauseAudioDevice(SDL_AudioDeviceID device, int pause);
int SDL_QueueAudio(SDL_AudioDeviceID device, const void *data, Uint32 size);
Uint32 SDL_GetQueuedAudioSize(SDL_AudioDeviceID device);
void SDL_ClearQueuedAudio(SDL_AudioDeviceID device);

/* ── Threads ── */
typedef struct SDL_Thread SDL_Thread;
typedef struct SDL_mutex SDL_mutex;
typedef struct SDL_cond SDL_cond;
typedef struct SDL_sem SDL_sem;
typedef int (*SDL_ThreadFunction)(void *data);
SDL_Thread *SDL_CreateThread(SDL_ThreadFunction fn, const char *name, void *data);
SDL_Thread *SDL_CreateThreadWithStackSize(SDL_ThreadFunction fn, const char *name, size_t stack, void *data);
void SDL_WaitThread(SDL_Thread *thread, int *status);
SDL_mutex *SDL_CreateMutex(void);
int SDL_LockMutex(SDL_mutex *mutex);
int SDL_UnlockMutex(SDL_mutex *mutex);
SDL_cond *SDL_CreateCond(void);
int SDL_CondSignal(SDL_cond *cond);
int SDL_CondWait(SDL_cond *cond, SDL_mutex *mutex);
SDL_sem *SDL_CreateSemaphore(Uint32 value);
int SDL_SemPost(SDL_sem *sem);
int SDL_SemWaitTimeout(SDL_sem *sem, Uint32 ms);

typedef enum { SDL_THREAD_PRIORITY_LOW, SDL_THREAD_PRIORITY_NORMAL, SDL_THREAD_PRIORITY_HIGH, SDL_THREAD_PRIORITY_TIME_CRITICAL } SDL_ThreadPriority;
int SDL_SetThreadPriority(SDL_ThreadPriority priority);
typedef int SDL_SpinLock;
void SDL_Delay(Uint32 ms);
static inline void SDL_AtomicLock(SDL_SpinLock *l) { while (__atomic_exchange_n(l, 1, __ATOMIC_ACQUIRE)) SDL_Delay(1); }
static inline void SDL_AtomicUnlock(SDL_SpinLock *l) { __atomic_store_n(l, 0, __ATOMIC_RELEASE); }
typedef struct { int value; } SDL_atomic_t;
static inline int SDL_AtomicGet(SDL_atomic_t *a) { return __atomic_load_n(&a->value, __ATOMIC_SEQ_CST); }
static inline int SDL_AtomicAdd(SDL_atomic_t *a, int v) { return __atomic_fetch_add(&a->value, v, __ATOMIC_SEQ_CST); }
static inline int SDL_AtomicSet(SDL_atomic_t *a, int v) { return __atomic_exchange_n(&a->value, v, __ATOMIC_SEQ_CST); }

#endif
