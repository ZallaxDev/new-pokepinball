/*
 * What the game uses of SDL (include/SDL.h) on iOS, by UIKit, OpenGL ES 3.0,
 * AVFAudio and GameController, with the scene life cycle that the iOS 27 SDK
 * requires.
 *
 * The game has a loop of its own, on the main thread. It starts once the
 * window's scene is there and never returns to UIKit: each frame it runs the
 * run loop for a moment (NxIos_Pump), which is where touches, dialogs and the
 * scene's notices come in. So nothing of UIKit interrupts it half way through
 * a frame, and nothing needs a lock but the sound.
 *
 * In the background no GL call is allowed: SDL_PollEvent does not return
 * there once the game has saved.
 */
#define GLES_SILENCE_DEPRECATION 1
#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CoreHaptics/CoreHaptics.h>
#import <GameController/GameController.h>
#import <OpenGLES/EAGL.h>
#import <OpenGLES/ES3/gl.h>
#import <OpenGLES/ES3/glext.h>
#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>
#include <mach/mach_time.h>
#include <os/lock.h>
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>

#include "SDL.h"
#include "nx_ios.h"
#include "nx_platform.h"

/* NxFoldWatch.swift */
extern void NxFoldWatch_Read(void *view);

static char sError[256] = "";
static void SetError(NSString *text)
{
    snprintf(sError, sizeof(sError), "%s", text.UTF8String ?: "");
}

/* ── Time ─────────────────────────────────────────────────────────────── */

Uint64 SDL_GetPerformanceCounter(void)
{
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}

Uint64 SDL_GetPerformanceFrequency(void)
{
    return 1000000000u;
}

static double Now(void)
{
    return SDL_GetPerformanceCounter() / 1e9;
}

Uint32 SDL_GetTicks(void)
{
    static Uint64 start;

    if (start == 0)
        start = SDL_GetPerformanceCounter();
    return (Uint32)((SDL_GetPerformanceCounter() - start) / 1000000u);
}

int SDL_SetThreadPriority(SDL_ThreadPriority priority)
{
    qos_class_t is = priority == SDL_THREAD_PRIORITY_LOW ? QOS_CLASS_UTILITY : priority == SDL_THREAD_PRIORITY_NORMAL ? QOS_CLASS_USER_INITIATED : QOS_CLASS_USER_INTERACTIVE;

    return pthread_set_qos_class_self_np(is, 0) == 0 ? 0 : -1;
}

void SDL_Delay(Uint32 ms)
{
    usleep(ms * 1000);
}

/* ── Events ───────────────────────────────────────────────────────────── */

#define MAX_EVENTS 512
static SDL_Event sEvents[MAX_EVENTS];
static unsigned sEventFirst, sEventCount;

int SDL_PushEvent(SDL_Event *event)
{
    if (sEventCount == MAX_EVENTS)
    {
        /* Full (a long load): a finger's move is worth nothing, the rest is. */
        if (event->type == SDL_FINGERMOTION || event->type == SDL_CONTROLLERAXISMOTION)
            return 0;
        sEventFirst = (sEventFirst + 1) % MAX_EVENTS, sEventCount--;
    }
    event->key.timestamp = SDL_GetTicks(); /* (the same place in all of them) */
    sEvents[(sEventFirst + sEventCount++) % MAX_EVENTS] = *event;
    return 1;
}

static void PushType(Uint32 type)
{
    SDL_Event e = {0};

    e.type = type;
    SDL_PushEvent(&e);
}

/* ── The view: fingers and keys ───────────────────────────────────────── */

static bool sSizeChanged = true, sBackground, sActive = true;
static Uint8 sKeys[SDL_NUM_SCANCODES];

@interface NXGameView : UIView
@end

@implementation NXGameView
{
    UITouch *_fingers[16]; /* (kept while down: their place is their number) */
}

+ (Class)layerClass
{
    return CAEAGLLayer.class;
}

- (instancetype)initWithFrame:(CGRect)frame
{
    if ((self = [super initWithFrame:frame]))
    {
        CAEAGLLayer *layer = (CAEAGLLayer *)self.layer;

        layer.opaque = YES;
        layer.drawableProperties = @{kEAGLDrawablePropertyRetainedBacking: @NO,
                                     kEAGLDrawablePropertyColorFormat: kEAGLColorFormatRGBA8};
        self.backgroundColor = UIColor.blackColor;
        self.multipleTouchEnabled = YES;
        self.exclusiveTouch = YES;
    }
    return self;
}

- (void)didMoveToWindow
{
    [super didMoveToWindow];
    if (self.window != nil)
    {
        CGFloat scale = self.window.windowScene.screen.nativeScale;

        self.contentScaleFactor = scale > 0 ? scale : 3;
        sSizeChanged = true;
    }
}

- (void)layoutSubviews
{
    [super layoutSubviews];
    /* Opened, closed, turned, or its part of the screen changed. */
    sSizeChanged = true;
}

- (void)send:(Uint32)type touches:(NSSet<UITouch *> *)touches
{
    CGSize size = self.bounds.size;

    if (size.width < 1 || size.height < 1)
        return;
    for (UITouch *touch in touches)
    {
        CGPoint p = [touch preciseLocationInView:self];
        SDL_Event e = {0};
        int at = -1;

        for (int i = 0; i < 16; i++)
            if (_fingers[i] == touch)
                at = i;
        for (int i = 0; i < 16 && at < 0 && type == SDL_FINGERDOWN; i++)
            if (_fingers[i] == nil)
                _fingers[at = i] = touch;
        if (at < 0)
            continue;
        e.type = type;
        e.tfinger.touchId = 1, e.tfinger.fingerId = at;
        e.tfinger.x = (float)(p.x / size.width), e.tfinger.y = (float)(p.y / size.height);
        e.tfinger.pressure = 1;
        SDL_PushEvent(&e);
        if (type == SDL_FINGERUP)
            _fingers[at] = nil;
    }
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    [self send:SDL_FINGERDOWN touches:touches];
}

- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    [self send:SDL_FINGERMOTION touches:touches];
}

- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    [self send:SDL_FINGERUP touches:touches];
}

- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    [self send:SDL_FINGERUP touches:touches];
}

@end

@interface NXGameController : UIViewController
@end

@implementation NXGameController

- (void)loadView
{
    self.view = [[NXGameView alloc] initWithFrame:UIScreen.mainScreen.bounds];
}

- (BOOL)prefersStatusBarHidden
{
    return YES;
}

- (BOOL)prefersHomeIndicatorAutoHidden
{
    return NO; /* dimmed instead, for a flipper pressed low not to leave */
}

- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures
{
    return UIRectEdgeAll;
}

- (UIInterfaceOrientationMask)supportedInterfaceOrientations
{
    return UIInterfaceOrientationMaskAll;
}

- (BOOL)canBecomeFirstResponder
{
    return YES;
}

- (void)viewDidAppear:(BOOL)animated
{
    [super viewDidAppear:animated];
    [self becomeFirstResponder];
}

/* A keyboard's keys (their codes are SDL's scancodes). */
- (void)keys:(NSSet<UIPress *> *)presses down:(BOOL)down rest:(NSMutableSet<UIPress *> *)rest
{
    for (UIPress *press in presses)
    {
        NSInteger code = press.key != nil ? (NSInteger)press.key.keyCode : 0;
        SDL_Event e = {0};

        if (code <= 0 || code >= SDL_NUM_SCANCODES)
        {
            [rest addObject:press];
            continue;
        }
        e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        e.key.repeat = down && sKeys[code];
        e.key.state = sKeys[code] = down;
        e.key.keysym.scancode = (SDL_Scancode)code;
        SDL_PushEvent(&e);
    }
}

- (void)pressesBegan:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event
{
    NSMutableSet *rest = [NSMutableSet set];

    [self keys:presses down:YES rest:rest];
    if (rest.count > 0)
        [super pressesBegan:rest withEvent:event];
}

- (void)pressesEnded:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event
{
    NSMutableSet *rest = [NSMutableSet set];

    [self keys:presses down:NO rest:rest];
    if (rest.count > 0)
        [super pressesEnded:rest withEvent:event];
}

- (void)pressesCancelled:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event
{
    [self pressesEnded:presses withEvent:event];
}

@end

static NXGameController *sController;

UIViewController *NxIos_Controller(void)
{
    return sController;
}

UIView *NxIos_View(void)
{
    return sController.view;
}

const Uint8 *SDL_GetKeyboardState(int *count)
{
    if (count != NULL)
        *count = SDL_NUM_SCANCODES;
    return sKeys;
}

SDL_Keycode SDL_GetKeyFromScancode(SDL_Scancode code)
{
    if (code >= 4 && code <= 29) /* letters, as on an American keyboard */
        return 'a' + (code - 4);
    return code == SDL_SCANCODE_SLASH ? '/' : (SDL_Keycode)(code | 1 << 30);
}

Uint32 SDL_GetMouseState(int *x, int *y)
{
    if (x != NULL)
        *x = 0;
    if (y != NULL)
        *y = 0;
    return 0;
}

/* ── The display's beat ───────────────────────────────────────────────── */

@interface NXBeat : NSObject
@end

static CADisplayLink *sLink;
static unsigned sBeats;

@implementation NXBeat
- (void)beat:(CADisplayLink *)link
{
    sBeats++;
}
@end

void NxIos_Pump(double seconds)
{
    @autoreleasepool
    {
        /* Everything that waits, then for more until the time is up. */
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, seconds, true);
        for (int i = 0; i < 32 && CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0, true) == kCFRunLoopRunHandledSource; i++)
            ;
    }
}

/* ── OpenGL ES ────────────────────────────────────────────────────────── */

struct SDL_Window
{
    int unused;
};
static struct SDL_Window sWindow;
static EAGLContext *sContext;
static GLuint sFramebuffer, sRenderbuffer;
static GLint sDrawableWidth, sDrawableHeight;

unsigned NxIos_ScreenFramebuffer(void)
{
    return sFramebuffer;
}

/* The layer's own picture as the framebuffer's, at the view's size now. (The
 * bindings are put back: nx_gfx_gl.c keeps count of them.) */
static void FitDrawable(void)
{
    GLint before = 0;

    if (sContext == nil || sBackground)
        return;
    sSizeChanged = false;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &before);
    glBindFramebuffer(GL_FRAMEBUFFER, sFramebuffer);
    glBindRenderbuffer(GL_RENDERBUFFER, sRenderbuffer);
    if (![sContext renderbufferStorage:GL_RENDERBUFFER fromDrawable:(CAEAGLLayer *)sController.view.layer])
        sSizeChanged = true; /* (no size yet: again next frame) */
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, sRenderbuffer);
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &sDrawableWidth);
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, &sDrawableHeight);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        NxLog_Write(NX_LOG_ERROR, "screen: framebuffer incomplete at %dx%d", sDrawableWidth, sDrawableHeight);
    else
        NxLog_Write(NX_LOG_VIDEO, "screen: %dx%d", sDrawableWidth, sDrawableHeight);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)before);
}

SDL_Window *SDL_CreateWindow(const char *title, int x, int y, int w, int h, Uint32 flags)
{
    return sController != nil ? &sWindow : NULL;
}

void SDL_DestroyWindow(SDL_Window *window)
{
}

SDL_GLContext SDL_GL_CreateContext(SDL_Window *window)
{
    sContext = [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3];
    if (sContext == nil || ![EAGLContext setCurrentContext:sContext])
    {
        SetError(@"no OpenGL ES 3.0");
        return NULL;
    }
    glGenFramebuffers(1, &sFramebuffer);
    glGenRenderbuffers(1, &sRenderbuffer);
    FitDrawable();
    return (__bridge void *)sContext;
}

void SDL_GL_DeleteContext(SDL_GLContext context)
{
    [EAGLContext setCurrentContext:nil];
    sContext = nil;
}

void SDL_GL_GetDrawableSize(SDL_Window *window, int *w, int *h)
{
    if (sSizeChanged)
        FitDrawable();
    *w = sDrawableWidth > 0 ? sDrawableWidth : 640, *h = sDrawableHeight > 0 ? sDrawableHeight : 960;
}

void SDL_GetWindowSize(SDL_Window *window, int *w, int *h)
{
    CGSize size = sController.view.bounds.size;

    if (w != NULL)
        *w = (int)size.width;
    if (h != NULL)
        *h = (int)size.height;
}

int SDL_GL_SetSwapInterval(int interval)
{
    return 0;
}

/* Shown, then the next beat of the display waited for with the run loop
 * going: the touches of the frame to come are the latest there are. The game
 * runs at 60 frames a second, always: a beat that does not come (Low Power
 * Mode's display at 30) is not waited for past its time. */
void SDL_GL_SwapWindow(SDL_Window *window)
{
    static double next;
    const double period = 1 / 60.0;
    unsigned beats;
    double now;

    if (sContext == nil || sBackground)
        return;
    glBindRenderbuffer(GL_RENDERBUFFER, sRenderbuffer);
    [sContext presentRenderbuffer:GL_RENDERBUFFER];
    now = Now();
    if (next == 0 || now > next + 4 * period)
        next = now;
    next += period;
    beats = sBeats;
    /* (By thousandths: whether a beat ends a run of the loop is not said.) */
    while (sBeats == beats && !sBackground && Now() < next + 0.003)
        NxIos_Pump(0.001);
    if (sBeats != beats)
        next = Now();
}

int SDL_GetWindowDisplayMode(SDL_Window *window, SDL_DisplayMode *mode)
{
    memset(mode, 0, sizeof(*mode));
    mode->w = sDrawableWidth, mode->h = sDrawableHeight;
    mode->refresh_rate = 60; /* the beat asked for, whatever the display's */
    return 0;
}

int SDL_GetWindowDisplayIndex(SDL_Window *window)
{
    return 0;
}

int SDL_GetNumDisplayModes(int display)
{
    return 0;
}

int SDL_GetDisplayMode(int display, int index, SDL_DisplayMode *mode)
{
    return -1;
}

int SDL_ShowSimpleMessageBox(Uint32 flags, const char *title, const char *message, SDL_Window *window)
{
    __block bool done = false;
    UIAlertController *alert;

    if (sController == nil || sBackground)
        return -1;
    alert = [UIAlertController alertControllerWithTitle:@(title) message:@(message)
                                         preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault
                                            handler:^(UIAlertAction *action) { done = true; }]];
    [(sController.presentedViewController ?: sController) presentViewController:alert animated:YES completion:nil];
    while (!done)
        NxIos_Pump(0.05);
    return 0;
}

int SDL_OpenURL(const char *url)
{
    NSURL *address = [NSURL URLWithString:@(url)];

    if (address == nil)
        return -1;
    [UIApplication.sharedApplication openURL:address options:@{} completionHandler:nil];
    return 0;
}

/* ── Controllers ──────────────────────────────────────────────────────── */

#define MAX_PADS 8
struct SDL_GameController
{
    void *controller; /* a GCController, retained; NULL: nothing here */
    SDL_JoystickID id;
    Uint8 buttons[SDL_CONTROLLER_BUTTON_MAX];
    Sint16 axes[SDL_CONTROLLER_AXIS_MAX];
    char name[64];
    void *engine, *player; /* its motors: CHHapticEngine, its player */
    bool noEngine;
};
static struct SDL_GameController sPads[MAX_PADS];

static GCController *Pad(int i)
{
    return (__bridge GCController *)sPads[i].controller;
}

static void ReadPad(int i, bool tell)
{
    GCExtendedGamepad *g = Pad(i).extendedGamepad;
    Uint8 b[SDL_CONTROLLER_BUTTON_MAX] = {0};
    Sint16 a[SDL_CONTROLLER_AXIS_MAX];

    if (g == nil)
        return;
    b[SDL_CONTROLLER_BUTTON_A] = g.buttonA.pressed, b[SDL_CONTROLLER_BUTTON_B] = g.buttonB.pressed;
    b[SDL_CONTROLLER_BUTTON_X] = g.buttonX.pressed, b[SDL_CONTROLLER_BUTTON_Y] = g.buttonY.pressed;
    b[SDL_CONTROLLER_BUTTON_BACK] = g.buttonOptions.pressed, b[SDL_CONTROLLER_BUTTON_START] = g.buttonMenu.pressed;
    b[SDL_CONTROLLER_BUTTON_LEFTSTICK] = g.leftThumbstickButton.pressed;
    b[SDL_CONTROLLER_BUTTON_RIGHTSTICK] = g.rightThumbstickButton.pressed;
    b[SDL_CONTROLLER_BUTTON_LEFTSHOULDER] = g.leftShoulder.pressed;
    b[SDL_CONTROLLER_BUTTON_RIGHTSHOULDER] = g.rightShoulder.pressed;
    b[SDL_CONTROLLER_BUTTON_DPAD_UP] = g.dpad.up.pressed, b[SDL_CONTROLLER_BUTTON_DPAD_DOWN] = g.dpad.down.pressed;
    b[SDL_CONTROLLER_BUTTON_DPAD_LEFT] = g.dpad.left.pressed, b[SDL_CONTROLLER_BUTTON_DPAD_RIGHT] = g.dpad.right.pressed;
    a[SDL_CONTROLLER_AXIS_LEFTX] = (Sint16)(g.leftThumbstick.xAxis.value * 32767);
    a[SDL_CONTROLLER_AXIS_LEFTY] = (Sint16)(g.leftThumbstick.yAxis.value * -32767);
    a[SDL_CONTROLLER_AXIS_RIGHTX] = (Sint16)(g.rightThumbstick.xAxis.value * 32767);
    a[SDL_CONTROLLER_AXIS_RIGHTY] = (Sint16)(g.rightThumbstick.yAxis.value * -32767);
    a[SDL_CONTROLLER_AXIS_TRIGGERLEFT] = (Sint16)(g.leftTrigger.value * 32767);
    a[SDL_CONTROLLER_AXIS_TRIGGERRIGHT] = (Sint16)(g.rightTrigger.value * 32767);
    for (int k = 0; k < SDL_CONTROLLER_BUTTON_MAX && tell; k++)
        if (b[k] != sPads[i].buttons[k])
        {
            SDL_Event e = {0};

            e.type = b[k] ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
            e.cbutton.which = sPads[i].id, e.cbutton.button = (Uint8)k, e.cbutton.state = b[k];
            SDL_PushEvent(&e);
        }
    for (int k = 0; k < SDL_CONTROLLER_AXIS_MAX && tell; k++)
        if (a[k] != sPads[i].axes[k])
        {
            SDL_Event e = {0};

            e.type = SDL_CONTROLLERAXISMOTION;
            e.caxis.which = sPads[i].id, e.caxis.axis = (Uint8)k, e.caxis.value = a[k];
            SDL_PushEvent(&e);
        }
    memcpy(sPads[i].buttons, b, sizeof(b));
    memcpy(sPads[i].axes, a, sizeof(a));
}

/* Those there are now, against those there were. */
static void FindPads(void)
{
    static SDL_JoystickID lastId;
    NSArray<GCController *> *all = GCController.controllers;

    for (int i = 0; i < MAX_PADS; i++)
        if (sPads[i].controller != NULL && ![all containsObject:Pad(i)])
        {
            SDL_Event e = {0};

            CFRelease(sPads[i].controller);
            if (sPads[i].player != NULL)
                CFRelease(sPads[i].player);
            if (sPads[i].engine != NULL)
                CFRelease(sPads[i].engine);
            e.type = SDL_CONTROLLERDEVICEREMOVED, e.cdevice.which = sPads[i].id;
            sPads[i].controller = sPads[i].engine = sPads[i].player = NULL;
            memset(sPads[i].buttons, 0, sizeof(sPads[i].buttons)), memset(sPads[i].axes, 0, sizeof(sPads[i].axes));
            SDL_PushEvent(&e);
        }
    for (GCController *c in all)
    {
        int at = -1;
        bool known = c.extendedGamepad == nil;

        for (int i = 0; i < MAX_PADS; i++)
        {
            known |= sPads[i].controller == (__bridge void *)c;
            if (sPads[i].controller == NULL && at < 0)
                at = i;
        }
        if (known || at < 0)
            continue;
        SDL_Event e = {0};

        sPads[at].controller = (void *)CFBridgingRetain(c);
        sPads[at].id = ++lastId;
        sPads[at].noEngine = false;
        snprintf(sPads[at].name, sizeof(sPads[at].name), "%s", (c.vendorName ?: @"controller").UTF8String);
        e.type = SDL_CONTROLLERDEVICEADDED, e.cdevice.which = at;
        SDL_PushEvent(&e);
    }
}

int NxIos_Pads(void)
{
    int count = 0;

    for (int i = 0; i < MAX_PADS; i++)
        count += sPads[i].controller != NULL;
    return count;
}

/* (Its events bring them, those there at the start too.) */
int SDL_NumJoysticks(void)
{
    return 0;
}

SDL_JoystickID SDL_JoystickGetDeviceInstanceID(int index)
{
    return index >= 0 && index < MAX_PADS && sPads[index].controller != NULL ? sPads[index].id : -1;
}

SDL_JoystickID SDL_JoystickInstanceID(SDL_Joystick *joystick)
{
    return joystick->id;
}

bool SDL_IsGameController(int index)
{
    return index >= 0 && index < MAX_PADS && sPads[index].controller != NULL;
}

SDL_GameController *SDL_GameControllerOpen(int index)
{
    if (!SDL_IsGameController(index))
        return NULL;
    ReadPad(index, false);
    return &sPads[index];
}

void SDL_GameControllerClose(SDL_GameController *pad)
{
}

SDL_Joystick *SDL_GameControllerGetJoystick(SDL_GameController *pad)
{
    return pad;
}

const char *SDL_GameControllerName(SDL_GameController *pad)
{
    return pad->name;
}

Uint16 SDL_GameControllerGetVendor(SDL_GameController *pad)
{
    return 0;
}

Uint16 SDL_GameControllerGetProduct(SDL_GameController *pad)
{
    return 0;
}

SDL_GameControllerType SDL_GameControllerGetType(SDL_GameController *pad)
{
    NSString *kind = pad->controller != NULL ? ((__bridge GCController *)pad->controller).productCategory : @"";

    if ([kind containsString:@"DualSense"])
        return SDL_CONTROLLER_TYPE_PS5;
    if ([kind containsString:@"DualShock"])
        return SDL_CONTROLLER_TYPE_PS4;
    if ([kind containsString:@"Switch Pro"])
        return SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO;
    if ([kind containsString:@"Joy-Con"])
        return SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR;
    return SDL_CONTROLLER_TYPE_XBOXONE; /* and those made like it (MFi) */
}

Uint8 SDL_GameControllerGetButton(SDL_GameController *pad, SDL_GameControllerButton button)
{
    return button >= 0 && button < SDL_CONTROLLER_BUTTON_MAX ? pad->buttons[button] : 0;
}

Sint16 SDL_GameControllerGetAxis(SDL_GameController *pad, SDL_GameControllerAxis axis)
{
    return axis >= 0 && axis < SDL_CONTROLLER_AXIS_MAX ? pad->axes[axis] : 0;
}

int SDL_GameControllerHasRumble(SDL_GameController *pad)
{
    return pad->controller != NULL && !pad->noEngine && ((__bridge GCController *)pad->controller).haptics != nil;
}

int SDL_GameControllerRumble(SDL_GameController *pad, Uint16 low, Uint16 high, Uint32 ms)
{
    @autoreleasepool
    {
        NSError *error = nil;

        if (pad->controller == NULL || pad->noEngine)
            return -1;
        if (pad->player != NULL)
        {
            /* (Renewed each frame while it is on: the one going is enough.) */
            if (low != 0 || high != 0)
                return 0;
            [(__bridge id<CHHapticPatternPlayer>)pad->player stopAtTime:0 error:nil];
            CFRelease(pad->player);
            pad->player = NULL;
            return 0;
        }
        if (low == 0 && high == 0)
            return 0;
        if (pad->engine == NULL)
        {
            CHHapticEngine *made =
                [((__bridge GCController *)pad->controller).haptics createEngineWithLocality:GCHapticsLocalityDefault];

            if (made == nil || ![made startAndReturnError:&error])
            {
                pad->noEngine = true;
                return -1;
            }
            pad->engine = (void *)CFBridgingRetain(made);
        }
        CHHapticEvent *event = [[CHHapticEvent alloc]
            initWithEventType:CHHapticEventTypeHapticContinuous
                   parameters:@[ [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity
                                                                               value:low / 65535.0f],
                                 [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticSharpness
                                                                               value:0.3f] ]
                 relativeTime:0
                     duration:2]; /* a game that stalls does not leave it on for long */
        CHHapticPattern *pattern = [[CHHapticPattern alloc] initWithEvents:@[ event ] parameters:@[] error:&error];
        CHHapticEngine *engine = (__bridge CHHapticEngine *)pad->engine;
        id<CHHapticPatternPlayer> player = pattern != nil ? [engine createPlayerWithPattern:pattern error:&error] : nil;

        if (player == nil || ![player startAtTime:0 error:&error])
        {
            /* (Stopped by the system meanwhile: another one next time.) */
            CFRelease(pad->engine);
            pad->engine = NULL;
            return -1;
        }
        pad->player = (void *)CFBridgingRetain(player);
    }
    return 0;
}

/* ── Polling ──────────────────────────────────────────────────────────── */

int SDL_PollEvent(SDL_Event *event)
{
    static bool fresh = true;

    if (sEventCount == 0 && fresh)
    {
        static unsigned polls;

        NxIos_Pump(0);
        FindPads();
        for (int i = 0; i < MAX_PADS; i++)
            if (sPads[i].controller != NULL)
                ReadPad(i, true);
        if (polls++ % 6 == 0 && sController.viewIfLoaded.window != nil)
            NxFoldWatch_Read((__bridge void *)sController.view);
        /* Out of sight, with everything told and saved: nothing goes on. */
        if (sEventCount == 0 && sBackground)
        {
            fflush(NULL);
            while (sBackground)
                NxIos_Pump(0.25);
        }
        fresh = sEventCount != 0;
    }
    if (sEventCount == 0)
    {
        fresh = true; /* the next frame's */
        return 0;
    }
    *event = sEvents[sEventFirst];
    sEventFirst = (sEventFirst + 1) % MAX_EVENTS;
    sEventCount--;
    fresh = sBackground; /* (once a frame, but until the queue stays empty there) */
    return 1;
}

/* ── Sound ────────────────────────────────────────────────────────────── */

#define RING_FRAMES 16384 /* a third of a second */
static struct
{
    AudioComponentInstance unit;
    os_unfair_lock lock;
    int16_t ring[RING_FRAMES * 2];
    unsigned first, count; /* in frames */
    bool wanted;           /* not paused by the game */
} sSound = {.lock = OS_UNFAIR_LOCK_INIT};

static OSStatus FillSound(void *context, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *time, UInt32 bus,
                          UInt32 frames, AudioBufferList *data)
{
    int16_t *out = data->mBuffers[0].mData;
    unsigned have;

    os_unfair_lock_lock(&sSound.lock);
    have = sSound.count < frames ? sSound.count : frames;
    for (unsigned i = 0; i < have; i++)
    {
        unsigned at = (sSound.first + i) % RING_FRAMES;
        out[i * 2] = sSound.ring[at * 2], out[i * 2 + 1] = sSound.ring[at * 2 + 1];
    }
    sSound.first = (sSound.first + have) % RING_FRAMES, sSound.count -= have;
    os_unfair_lock_unlock(&sSound.lock);
    memset(out + have * 2, 0, (frames - have) * 4);
    return noErr;
}

/* Started and stopped on a queue of its own, in the order asked: the session
 * may take a while to answer, and the game does not wait for it. */
static dispatch_queue_t SoundQueue(void)
{
    static dispatch_queue_t queue;
    static dispatch_once_t once;

    dispatch_once(&once, ^{ queue = dispatch_queue_create("game.sound", DISPATCH_QUEUE_SERIAL); });
    return queue;
}

static void StartSound(void)
{
    AudioComponentInstance unit = sSound.unit;

    if (unit == NULL || !sSound.wanted || sBackground)
        return;
    dispatch_async(SoundQueue(), ^{
        NSError *error = nil;

        if (![AVAudioSession.sharedInstance setActive:YES error:&error])
            NxLog_Write(NX_LOG_AUDIO, "audio session: %s", error.localizedDescription.UTF8String);
        AudioOutputUnitStart(unit);
    });
}

static void StopSound(void)
{
    AudioComponentInstance unit = sSound.unit;

    if (unit != NULL)
        dispatch_async(SoundQueue(), ^{ AudioOutputUnitStop(unit); });
}

SDL_AudioDeviceID SDL_OpenAudioDevice(const char *device, int capture, const SDL_AudioSpec *want, SDL_AudioSpec *have,
                                      int allowed)
{
    AVAudioSession *session = AVAudioSession.sharedInstance;
    AudioComponentDescription description = {.componentType = kAudioUnitType_Output,
                                             .componentSubType = kAudioUnitSubType_RemoteIO,
                                             .componentManufacturer = kAudioUnitManufacturer_Apple};
    AudioStreamBasicDescription format = {.mSampleRate = want->freq,
                                          .mFormatID = kAudioFormatLinearPCM,
                                          .mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked,
                                          .mBytesPerPacket = 4,
                                          .mFramesPerPacket = 1,
                                          .mBytesPerFrame = 4,
                                          .mChannelsPerFrame = 2,
                                          .mBitsPerChannel = 16};
    AURenderCallbackStruct callback = {FillSound, NULL};
    AudioComponent component = AudioComponentFindNext(NULL, &description);

    /* Heard with the phone in silence too, as games are. */
    [session setCategory:AVAudioSessionCategoryPlayback error:nil];
    [session setPreferredSampleRate:want->freq error:nil];
    [session setPreferredIOBufferDuration:0.010 error:nil];
    if (component == NULL || AudioComponentInstanceNew(component, &sSound.unit) != noErr
        || AudioUnitSetProperty(sSound.unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &format,
                                sizeof(format)) != noErr
        || AudioUnitSetProperty(sSound.unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &callback,
                                sizeof(callback)) != noErr
        || AudioUnitInitialize(sSound.unit) != noErr)
    {
        SetError(@"no sound output");
        sSound.unit = NULL;
        return 0;
    }
    [NSNotificationCenter.defaultCenter addObserverForName:AVAudioSessionInterruptionNotification object:nil
                                                     queue:NSOperationQueue.mainQueue
                                                usingBlock:^(NSNotification *note) {
        if ([note.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue] == AVAudioSessionInterruptionTypeEnded)
            StartSound(); /* a call, an alarm: over */
    }];
    [NSNotificationCenter.defaultCenter addObserverForName:AVAudioSessionMediaServicesWereResetNotification object:nil
                                                     queue:NSOperationQueue.mainQueue
                                                usingBlock:^(NSNotification *note) {
        StartSound();
    }];
    *have = *want;
    return 1;
}

void SDL_CloseAudioDevice(SDL_AudioDeviceID device)
{
    AudioComponentInstance unit = sSound.unit;

    if (unit == NULL)
        return;
    sSound.unit = NULL;
    /* (After what was asked before.) */
    dispatch_sync(SoundQueue(), ^{
        AudioOutputUnitStop(unit);
        AudioComponentInstanceDispose(unit);
    });
}

void SDL_PauseAudioDevice(SDL_AudioDeviceID device, int pause)
{
    sSound.wanted = !pause;
    if (pause)
        StopSound();
    else
        StartSound();
}

int SDL_QueueAudio(SDL_AudioDeviceID device, const void *data, Uint32 size)
{
    const int16_t *samples = data;
    unsigned frames = size / 4;

    os_unfair_lock_lock(&sSound.lock);
    if (frames > RING_FRAMES - sSound.count)
        frames = RING_FRAMES - sSound.count;
    for (unsigned i = 0; i < frames; i++)
    {
        unsigned at = (sSound.first + sSound.count + i) % RING_FRAMES;
        sSound.ring[at * 2] = samples[i * 2], sSound.ring[at * 2 + 1] = samples[i * 2 + 1];
    }
    sSound.count += frames;
    os_unfair_lock_unlock(&sSound.lock);
    return 0;
}

Uint32 SDL_GetQueuedAudioSize(SDL_AudioDeviceID device)
{
    unsigned count;

    os_unfair_lock_lock(&sSound.lock);
    count = sSound.count;
    os_unfair_lock_unlock(&sSound.lock);
    return count * 4;
}

void SDL_ClearQueuedAudio(SDL_AudioDeviceID device)
{
    os_unfair_lock_lock(&sSound.lock);
    sSound.first = sSound.count = 0;
    os_unfair_lock_unlock(&sSound.lock);
}

/* ── Threads ──────────────────────────────────────────────────────────── */

struct SDL_Thread
{
    pthread_t thread;
    SDL_ThreadFunction fn;
    void *data;
    int status;
    char name[32];
};
struct SDL_mutex { pthread_mutex_t m; };
struct SDL_cond { pthread_cond_t c; };
struct SDL_sem { pthread_mutex_t m; pthread_cond_t c; Uint32 value; };

static void *RunThread(void *context)
{
    SDL_Thread *t = context;

    pthread_setname_np(t->name);
    @autoreleasepool
    {
        t->status = t->fn(t->data);
    }
    return NULL;
}

SDL_Thread *SDL_CreateThreadWithStackSize(SDL_ThreadFunction fn, const char *name, size_t stack, void *data)
{
    SDL_Thread *t = calloc(1, sizeof(*t));
    pthread_attr_t attributes;
    int failed;

    if (t == NULL)
        return NULL;
    t->fn = fn, t->data = data;
    snprintf(t->name, sizeof(t->name), "%s", name != NULL ? name : "game");
    pthread_attr_init(&attributes);
    if (stack < 1024 * 1024)
        stack = 1024 * 1024;
    pthread_attr_setstacksize(&attributes, (stack + 16383) & ~(size_t)16383);
    pthread_attr_set_qos_class_np(&attributes, QOS_CLASS_USER_INITIATED, 0);
    failed = pthread_create(&t->thread, &attributes, RunThread, t);
    pthread_attr_destroy(&attributes);
    if (failed)
    {
        free(t);
        return NULL;
    }
    return t;
}

SDL_Thread *SDL_CreateThread(SDL_ThreadFunction fn, const char *name, void *data)
{
    return SDL_CreateThreadWithStackSize(fn, name, 0, data);
}

void SDL_WaitThread(SDL_Thread *t, int *status)
{
    if (t == NULL)
        return;
    pthread_join(t->thread, NULL);
    if (status != NULL)
        *status = t->status;
    free(t);
}

SDL_mutex *SDL_CreateMutex(void)
{
    SDL_mutex *m = calloc(1, sizeof(*m));
    pthread_mutexattr_t attributes;

    if (m == NULL)
        return NULL;
    pthread_mutexattr_init(&attributes);
    pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_RECURSIVE); /* as SDL's */
    pthread_mutex_init(&m->m, &attributes);
    pthread_mutexattr_destroy(&attributes);
    return m;
}

int SDL_LockMutex(SDL_mutex *m)
{
    return pthread_mutex_lock(&m->m);
}

int SDL_UnlockMutex(SDL_mutex *m)
{
    return pthread_mutex_unlock(&m->m);
}

SDL_cond *SDL_CreateCond(void)
{
    SDL_cond *c = calloc(1, sizeof(*c));

    if (c != NULL)
        pthread_cond_init(&c->c, NULL);
    return c;
}

int SDL_CondSignal(SDL_cond *c)
{
    return pthread_cond_signal(&c->c);
}

int SDL_CondWait(SDL_cond *c, SDL_mutex *m)
{
    return pthread_cond_wait(&c->c, &m->m);
}

SDL_sem *SDL_CreateSemaphore(Uint32 value)
{
    SDL_sem *s = calloc(1, sizeof(*s));

    if (s == NULL)
        return NULL;
    pthread_mutex_init(&s->m, NULL);
    pthread_cond_init(&s->c, NULL);
    s->value = value;
    return s;
}

int SDL_SemPost(SDL_sem *s)
{
    pthread_mutex_lock(&s->m);
    s->value++;
    pthread_cond_signal(&s->c);
    pthread_mutex_unlock(&s->m);
    return 0;
}

int SDL_SemWaitTimeout(SDL_sem *s, Uint32 ms)
{
    double end = Now() + ms / 1e3, left;
    int result = 1; /* SDL_MUTEX_TIMEDOUT */

    pthread_mutex_lock(&s->m);
    while (s->value == 0 && (left = end - Now()) > 0)
    {
        struct timespec wait = {(time_t)left, (long)((left - (time_t)left) * 1e9)};
        pthread_cond_timedwait_relative_np(&s->c, &s->m, &wait);
    }
    if (s->value > 0)
        s->value--, result = 0;
    pthread_mutex_unlock(&s->m);
    return result;
}

/* ── Start and end ────────────────────────────────────────────────────── */

int SDL_Init(Uint32 flags)
{
    static NXBeat *beat;

    SDL_GetTicks();
    if (sLink == nil)
    {
        beat = [NXBeat new];
        sLink = [CADisplayLink displayLinkWithTarget:beat selector:@selector(beat:)];
        sLink.preferredFrameRateRange = CAFrameRateRangeMake(60, 60, 60);
        [sLink addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    }
    UIApplication.sharedApplication.idleTimerDisabled = YES;
    FindPads();
    return 0;
}

void SDL_Quit(void)
{
    [sLink invalidate];
    sLink = nil;
}

const char *SDL_GetError(void)
{
    return sError;
}

void SDL_free(void *p)
{
    free(p);
}

/* ── The application and its scene ────────────────────────────────────── */

@interface NXSceneDelegate : UIResponder <UIWindowSceneDelegate>
@property(nonatomic, strong) UIWindow *window;
@end

@interface NXAppDelegate : UIResponder <UIApplicationDelegate>
@end

static UIBackgroundTaskIdentifier sTask;

@implementation NXSceneDelegate

- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session
      options:(UISceneConnectionOptions *)options
{
    static bool started;

    if (![scene isKindOfClass:UIWindowScene.class])
        return;
    if (sController == nil)
        sController = [NXGameController new];
    self.window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene *)scene];
    self.window.rootViewController = sController;
    self.window.backgroundColor = UIColor.blackColor;
    [self.window makeKeyAndVisible];
    if (!started)
    {
        /* Once UIKit has done with the launch. */
        started = true;
        [self performSelector:@selector(play) withObject:nil afterDelay:0];
    }
}

- (void)play
{
    static char name[] = "game";
    static char *arguments[] = {name, NULL};

    [sController.view layoutIfNeeded];
    SDL_main(1, arguments);
    /* (The game left by itself: there is nothing behind it to show.) */
    fflush(NULL);
    _exit(0);
}

- (void)sceneDidBecomeActive:(UIScene *)scene
{
    sActive = true;
    [sController setNeedsUpdateOfScreenEdgesDeferringSystemGestures];
}

- (void)sceneWillResignActive:(UIScene *)scene
{
    sActive = false;
}

- (void)sceneDidEnterBackground:(UIScene *)scene
{
    UIApplication *app = UIApplication.sharedApplication;

    if (sBackground)
        return;
    /* What was sent to the GPU ends here; the game then hears of it, saves,
     * and waits in SDL_PollEvent. */
    if (sContext != nil && EAGLContext.currentContext == sContext)
        glFinish();
    sBackground = true;
    memset(sKeys, 0, sizeof(sKeys));
    PushType(SDL_APP_WILLENTERBACKGROUND);
    sTask = [app beginBackgroundTaskWithName:@"save" expirationHandler:^{
        [app endBackgroundTask:sTask];
        sTask = UIBackgroundTaskInvalid;
    }];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        if (sTask != UIBackgroundTaskInvalid)
            [app endBackgroundTask:sTask];
        sTask = UIBackgroundTaskInvalid;
    });
}

- (void)sceneWillEnterForeground:(UIScene *)scene
{
    if (!sBackground)
        return;
    sBackground = false;
    sSizeChanged = true; /* it may have been opened or closed meanwhile */
    PushType(SDL_APP_DIDENTERFOREGROUND);
}

@end

@implementation NXAppDelegate

- (BOOL)application:(UIApplication *)application
    didFinishLaunchingWithOptions:(NSDictionary<UIApplicationLaunchOptionsKey, id> *)options
{
    return YES;
}

- (UISceneConfiguration *)application:(UIApplication *)application
    configurationForConnectingSceneSession:(UISceneSession *)session
                                   options:(UISceneConnectionOptions *)options
{
    UISceneConfiguration *configuration = [[UISceneConfiguration alloc] initWithName:@"Game" sessionRole:session.role];

    configuration.delegateClass = NXSceneDelegate.class;
    return configuration;
}

@end

int main(int argc, char **argv)
{
    @autoreleasepool
    {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass(NXAppDelegate.class));
    }
}
