#ifndef AMETHYST_RENDERER_CONFIG_H
#define AMETHYST_RENDERER_CONFIG_H

#define RENDERER_GL4ES 1
#define RENDERER_MESA_GALLIUM_ZINK 2
#define RENDERER_MESA_GALLIUM_VIRGL 3
#define RENDERER_VULKAN 4
#define RENDERER_MESA_GALLIUM_FREEDRENO 5

int pojavConfigureRenderer(void);
void *maybe_load_vulkan(void);

#endif
