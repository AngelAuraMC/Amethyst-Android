#include <jni.h>
#include <assert.h>
#include <dlfcn.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <unistd.h>

#include <EGL/egl.h>
#include "ctxbridges/renderer_config.h"
#include "ctxbridges/virgl_bridge.h"
#include <androidnsbypass/nsbypass_t.h>
#include <androidnsbypass/nsbypass.h>
#ifdef GLES_TEST
#include <GLES2/gl2.h>
#endif

#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <android/rect.h>
#include <string.h>
#include <environ/environ.h>
#include <android/dlext.h>
#include "utils.h"
#include "ctxbridges/bridge_tbl.h"

#define GLFW_CLIENT_API 0x22001
/* Consider GLFW_NO_API as Vulkan API */
#define GLFW_NO_API 0
#define GLFW_OPENGL_API 0x30001

// This means that the function is an external API and that it will be used
#define EXTERNAL_API __attribute__((used))
// This means that you are forced to have this function/variable for ABI compatibility
#define ABI_COMPAT __attribute__((unused))


#include "ctxbridges/egl_loader.h"

EXTERNAL_API void pojavTerminate() {
    printf("EGLBridge: Terminating\n");

    if (pojav_environ->config_renderer == RENDERER_MESA_GALLIUM_VIRGL)
        virglEglTerminate();
    else if (pojav_environ->mesa || pojav_environ->config_renderer == RENDERER_GL4ES)
        gl_terminate();
}

JNIEXPORT void JNICALL Java_net_kdt_pojavlaunch_utils_JREUtils_setupBridgeWindow(JNIEnv* env, ABI_COMPAT jclass clazz, jobject surface) {
    pojav_environ->pojavWindow = ANativeWindow_fromSurface(env, surface);
    if(br_setup_window != NULL) br_setup_window();
}


JNIEXPORT void JNICALL
Java_net_kdt_pojavlaunch_utils_JREUtils_releaseBridgeWindow(ABI_COMPAT JNIEnv *env, ABI_COMPAT jclass clazz) {
    ANativeWindow_release(pojav_environ->pojavWindow);
}

EXTERNAL_API void* pojavGetCurrentContext() {
    if (pojav_environ->config_renderer == RENDERER_MESA_GALLIUM_VIRGL)
        return virglEglGetCurrentContext();
    return br_get_current ? br_get_current() : NULL;
}

static void *g_vulkan_ptr = NULL;
static struct android_namespace_t* vulkanLoaderNs;
void* load_turnip_vulkan() {
    if(getenv("POJAV_LOAD_TURNIP") == NULL) return NULL;
    if(g_vulkan_ptr) return g_vulkan_ptr;

    const char* native_dir = getenv("POJAV_NATIVEDIR");
    const char* cache_dir = getenv("TMPDIR");
    vulkanLoaderNs = private_create_namespace(
            "vulkan-loader-NS",
            NULL,
            NULL,
            ANDROID_NAMESPACE_TYPE_SHARED_ISOLATED,
            NULL,
            NULL,
            __builtin_return_address(0)
            );
    // Load the hook so it's first to the symbol table and thus hooks
    linker_ns_dlopen("liblinkerhook.so", RTLD_LOCAL | RTLD_NOW, vulkanLoaderNs);
    // Grants the namespace access to system libs.
    private_link_namespaces_all_libs(vulkanLoaderNs, get_escape_namespace());
    #if defined(__aarch64__) || defined(__x86_64__)
    #define VULKAN_LOADER_PATH "/system/lib64/libvulkan.so"
    #elif defined(__arm__) || defined(__i386__)
    #define VULKAN_LOADER_PATH "/system/lib/libvulkan.so"
    #endif
    return linker_ns_dlopen_unique(
            VULKAN_LOADER_PATH,
            cache_dir,
            RTLD_LOCAL | RTLD_NOW,
            vulkanLoaderNs);
}

static void set_vulkan_ptr(void* ptr) {
    char envval[64];
    sprintf(envval, "%"PRIxPTR, (uintptr_t)ptr);
    g_vulkan_ptr = ptr;
    setenv("VULKAN_PTR", envval, 1);
}

void load_vulkan() {
    if(android_get_device_api_level() >= 28) { // the loader does not support below that
#ifdef ADRENO_POSSIBLE
        void* result = load_turnip_vulkan();
        if(result != NULL) {
            printf("AdrenoSupp: Loaded Turnip, loader address: %p\n", result);
            set_vulkan_ptr(result);
            return;
        }
#endif
    }
    printf("OSMDroid: loading vulkan regularly...\n");
    void* vulkan_ptr = dlopen("libvulkan.so", RTLD_LAZY | RTLD_LOCAL);
    printf("OSMDroid: loaded vulkan, ptr=%p\n", vulkan_ptr);
    set_vulkan_ptr(vulkan_ptr);
}

int pojavConfigureRenderer(void) {
    if (pojav_environ->renderer_configured) return 0;

    const char *renderer = getenv("AMETHYST_RENDERER");
    if (!renderer) return -1;

    pojav_environ->mesa = false;
    pojav_environ->desktop_gl = false;
    pojav_environ->zink = false;

    if (!strcmp(renderer, "mesa_gallium_zink")) {
        pojav_environ->config_renderer = RENDERER_MESA_GALLIUM_ZINK;
        pojav_environ->mesa = pojav_environ->desktop_gl = pojav_environ->zink = true;
        setenv("GALLIUM_DRIVER", "zink", 1);
        setenv("MESA_LOADER_DRIVER_OVERRIDE", "zink", 0);
    } else if (!strcmp(renderer, "mesa_gallium_virgl")) {
        pojav_environ->config_renderer = RENDERER_MESA_GALLIUM_VIRGL;
        pojav_environ->mesa = pojav_environ->desktop_gl = true;
        setenv("GALLIUM_DRIVER", "virpipe", 1);
        setenv("MESA_LOADER_DRIVER_OVERRIDE", "virpipe", 0);
    } else if (!strcmp(renderer, "mesa_gallium_freedreno")) {
        pojav_environ->config_renderer = RENDERER_MESA_GALLIUM_FREEDRENO;
        pojav_environ->mesa = pojav_environ->desktop_gl = true;
        setenv("GALLIUM_DRIVER", "freedreno", 1);
        setenv("MESA_LOADER_DRIVER_OVERRIDE", "kgsl", 0);
    } else if (!strncmp(renderer, "opengles", 8)) {
        pojav_environ->config_renderer = RENDERER_GL4ES;
    } else {
        fprintf(stderr, "EGLBridge: unsupported renderer: %s\n", renderer);
        return -1;
    }
    const char *forceVsync = getenv("FORCE_VSYNC");
    pojav_environ->force_vsync = forceVsync && !strcmp(forceVsync, "true");
    pojav_environ->renderer_configured = true;
    return 0;
}

int pojavInitOpenGL() {
    if (pojavConfigureRenderer() != 0) return -1;

    if (pojav_environ->config_renderer == RENDERER_MESA_GALLIUM_VIRGL)
        return virglEglInit() ? 0 : -1;

    if (pojav_environ->zink && !maybe_load_vulkan()) return -1;

    set_gl_bridge_tbl();

    if (!br_init()) return -1;

    br_setup_window();
    return 0;
}

extern void updateMonitorSize(int width, int height);

EXTERNAL_API int pojavInit() {
    pojav_environ->glfwThreadVmEnv = get_attached_env(pojav_environ->runtimeJavaVMPtr);
    if(pojav_environ->glfwThreadVmEnv == NULL) {
        printf("Failed to attach Java-side JNIEnv to GLFW thread\n");
        return 0;
    }
    ANativeWindow_acquire(pojav_environ->pojavWindow);
    pojav_environ->savedWidth = ANativeWindow_getWidth(pojav_environ->pojavWindow);
    pojav_environ->savedHeight = ANativeWindow_getHeight(pojav_environ->pojavWindow);
    ANativeWindow_setBuffersGeometry(pojav_environ->pojavWindow,pojav_environ->savedWidth,pojav_environ->savedHeight,AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM);
    updateMonitorSize(pojav_environ->savedWidth, pojav_environ->savedHeight);
    if (pojavInitOpenGL() != 0) return 0;
    return 1;
}

EXTERNAL_API void pojavSetWindowHint(int hint, int value) {
    if (hint != GLFW_CLIENT_API) return;
    switch (value) {
        case GLFW_NO_API:
            pojav_environ->config_renderer = RENDERER_VULKAN;
            /* Nothing to do: initialization is handled in Java-side */
            // pojavInitVulkan();
            break;
        case GLFW_OPENGL_API: {
            if (pojav_environ->config_renderer == RENDERER_VULKAN)
                pojav_environ->renderer_configured = false;
            pojavConfigureRenderer();
            /* Nothing to do: initialization is called in pojavCreateContext */
            // pojavInitOpenGL();
            break;
        }
        default:
            printf("GLFW: Unimplemented API 0x%x\n", value);
            abort();
    }
}

EXTERNAL_API void pojavSwapBuffers() {
    if (pojav_environ->config_renderer == RENDERER_MESA_GALLIUM_VIRGL)
        virglEglSwapBuffers();
    else if (br_swap_buffers) br_swap_buffers();
}


EXTERNAL_API void pojavMakeCurrent(void* window) {
    if (pojav_environ->config_renderer == RENDERER_MESA_GALLIUM_VIRGL)
        virglEglMakeCurrent(window);
    else if (br_make_current) br_make_current((basic_render_window_t*)window);
}

EXTERNAL_API void* pojavCreateContext(void* contextSrc) {
    if (pojav_environ->config_renderer == RENDERER_VULKAN) {
        return (void *) pojav_environ->pojavWindow;
    }
    if (pojav_environ->config_renderer == RENDERER_MESA_GALLIUM_VIRGL)
        return virglEglCreateContext(contextSrc);
    return br_init_context ? br_init_context((basic_render_window_t*)contextSrc) : NULL;
}

void* maybe_load_vulkan() {
    // We use the env var because
    // 1. it's easier to do that
    // 2. all Vulkan clients must share the same loader instance
    if(getenv("VULKAN_PTR") == NULL) load_vulkan();
    return (void*) strtoul(getenv("VULKAN_PTR"), NULL, 0x10);
}

EXTERNAL_API JNIEXPORT jlong JNICALL
Java_org_lwjgl_vulkan_VK_getVulkanDriverHandle(ABI_COMPAT JNIEnv *env, ABI_COMPAT jclass thiz) {
    printf("EGLBridge: LWJGL-side Vulkan loader requested the Vulkan handle\n");
    return (jlong) maybe_load_vulkan();
}

EXTERNAL_API void pojavSwapInterval(int interval) {
    if (pojav_environ->config_renderer == RENDERER_MESA_GALLIUM_VIRGL)
        virglEglSwapInterval(interval);
    else if (br_swap_interval) br_swap_interval(interval);
}

