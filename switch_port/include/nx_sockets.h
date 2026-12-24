/*
 * The Switch's sockets, which a program starts and stops for the whole of
 * itself: the log by nxlink and the downloads use them, each when it needs to,
 * from its own thread. They are started by the first and stopped by the last.
 */
#ifndef NX_SOCKETS_H
#define NX_SOCKETS_H

#ifdef __SWITCH__
#include <stdbool.h>

/* False: there are none (the log says why), and nothing is to be given back. */
bool NxSockets_Take(void);
void NxSockets_Give(void);
#endif

#endif
