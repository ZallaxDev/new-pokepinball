#ifndef NX_IOS_H
#define NX_IOS_H
/* Between sdl_ios.m, nx_ios.m and NxFoldWatch.swift. */
#ifdef __OBJC__
#import <UIKit/UIKit.h>
UIViewController *NxIos_Controller(void); /* the game's, or NULL before it is there */
UIView *NxIos_View(void);
#endif
#include <stdbool.h>
int NxIos_Pads(void); /* controllers connected */
/* The run loop, a little: touches, notifications, dialogs. */
void NxIos_Pump(double seconds);
#endif
