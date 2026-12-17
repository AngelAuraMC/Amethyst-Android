#ifndef AMETHYST_VIRGL_BRIDGE_H
#define AMETHYST_VIRGL_BRIDGE_H

#include <stdbool.h>
#include <stdint.h>

bool virglServerLoad(void);
int virglServerStart(void);
void virglServerPresent(uint32_t handle);
void virglServerInterval(int interval);
void virglServerStop(void);
int virglEglInit(void);
void *virglEglCreateContext(void *share);
void *virglEglGetCurrentContext(void);
void virglEglMakeCurrent(void *context);
void virglEglSwapBuffers(void);
void virglEglSwapInterval(int interval);
void virglEglTerminate(void);
void *virglEglGetDisplay(void);
void *virglEglCreateSurface(void *display, void *config);
bool virglEglPresentSurface(void *display, void *surface);

#endif
