
#include "environ/environ.h"
#include "utils.h"
#include "native_hooks.h"
#include "log.h"
#include "SDL3/SDL.h"
#include "ctxbridges/renderer_config.h"
#include "ctxbridges/virgl_bridge.h"
#include <EGL/egl.h>

#include <bytehook.h>
#include <dlfcn.h>
#include <jni.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

DECL_DLSYM(SDL_InitSubSystem)
DECL_DLSYM(SDL_OpenGamepad)
DECL_DLSYM(SDL_OpenJoystick)
DECL_DLSYM(SDL_CloseGamepad)
DECL_DLSYM(SDL_CloseJoystick)
DECL_DLSYM(SDL_SetHint);
DECL_DLSYM(SDL_SetTextInputArea);
DECL_DLSYM(SDL_SetError);
DECL_DLSYM(SDL_GetError);

static SDL_FunctionPointer (*real_load_function)(SDL_SharedObject *, const char *);
static SDL_FunctionPointer (*real_egl_get_proc)(const char *);
static bool (*real_init_subsystem)(SDL_InitFlags);
static EGLBoolean (*mesa_choose_config)(EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *);

static bool prepare_video(SDL_InitFlags flags) {
    if (!(flags & SDL_INIT_VIDEO)) return true;
    if (pojavConfigureRenderer() != 0) return false;
    return !pojav_environ->zink || maybe_load_vulkan() != NULL;
}

static bool sdl_virgl(void) { return pojavConfigureRenderer() == 0 && pojav_environ->config_renderer == RENDERER_MESA_GALLIUM_VIRGL; }

static EGLDisplay virgl_get_display(EGLNativeDisplayType display) { return virglEglGetDisplay(); }

static EGLSurface virgl_window_surface(EGLDisplay display, EGLConfig config, EGLNativeWindowType window, const EGLint *attrs) {
    return virglEglCreateSurface(display, config);
}

static EGLBoolean virgl_choose_config(EGLDisplay display, const EGLint *attrs, EGLConfig *configs, EGLint size, EGLint *count) {
    EGLint fixed[128];
    if (attrs) {
        int n = 0;
        while (attrs[n] != EGL_NONE) {
            if (n >= 126) return EGL_FALSE;
            fixed[n] = attrs[n];
            fixed[n + 1] = attrs[n] == EGL_SURFACE_TYPE ? EGL_PBUFFER_BIT : attrs[n + 1];
            n += 2;
        }
        fixed[n] = EGL_NONE;
        attrs = fixed;
    }
    return mesa_choose_config(display, attrs, configs, size, count);
}

static EGLBoolean virgl_swap_buffers(EGLDisplay display, EGLSurface surface) {
    return virglEglPresentSurface(display, surface) ? EGL_TRUE : EGL_FALSE;
}

static EGLBoolean virgl_swap_interval(EGLDisplay display, EGLint interval) {
    virglEglSwapInterval(interval);
    return EGL_TRUE;
}

static void *sdl_egl_resolve(const char *name, void *resolved) {
    if (!resolved || !sdl_virgl()) return resolved;
    if (!strcmp(name, "eglGetDisplay")) return (void *)virgl_get_display;
    if (!strcmp(name, "eglCreateWindowSurface")) return (void *)virgl_window_surface;
    if (!strcmp(name, "eglSwapBuffers")) return (void *)virgl_swap_buffers;
    if (!strcmp(name, "eglSwapInterval")) return (void *)virgl_swap_interval;
    if (!strcmp(name, "eglChooseConfig")) {
        if (resolved != (void *)virgl_choose_config)
            mesa_choose_config = (void *)resolved;
        return (void *)virgl_choose_config;
    }
    return resolved;
}

static SDL_FunctionPointer mesa_load_function(SDL_SharedObject *handle, const char *name) {
    return (SDL_FunctionPointer)sdl_egl_resolve(name, (void *)real_load_function(handle, name));
}

static SDL_FunctionPointer mesa_egl_get_proc(const char *name) {
    return (SDL_FunctionPointer)sdl_egl_resolve(name, (void *)real_egl_get_proc(name));
}

static bool mesa_init_subsystem(SDL_InitFlags flags) {
    return prepare_video(flags) && real_init_subsystem(flags);
}

// LWJGL resolves SDL entry points with dlsym; SDL itself calls SDL_LoadFunction via PLT.
void *sdl_mesa_resolve(const char *name, void *resolved) {
    if (!resolved) return NULL;

    if (!strcmp(name, "SDL_InitSubSystem") && resolved != (void *)mesa_init_subsystem) {
        real_init_subsystem = (void *)resolved;
        return (void *)mesa_init_subsystem;
    }
    if (!strcmp(name, "SDL_LoadFunction") && resolved != (void *)mesa_load_function) {
        real_load_function = (void *)resolved;
        return (void *)mesa_load_function;
    }
    if (!strcmp(name, "SDL_EGL_GetProcAddress") && resolved != (void *)mesa_egl_get_proc) {
        real_egl_get_proc = (void *)resolved;
        return (void *)mesa_egl_get_proc;
    }
    return resolved;
}

static SDL_FunctionPointer custom_SDL_LoadFunction_Func(SDL_SharedObject *handle, const char *name) {
    SDL_FunctionPointer result = BYTEHOOK_CALL_PREV(custom_SDL_LoadFunction_Func, __typeof__(&SDL_LoadFunction), handle, name);
    BYTEHOOK_POP_STACK();
    return (SDL_FunctionPointer)sdl_egl_resolve(name, (void *)result);
}


static bool custom_SDL_InitSubSystem_Func(SDL_InitFlags flags) {
    if (!prepare_video(flags)) return false;
    // Call notifyLauncher on SDL_InitSubSystem, this sets up all the JNI stuff needed by SDL.
    TRY_ATTACH_ENV(dvm_env, pojav_environ->dalvikJavaVMPtr, "SDL_InitSubSystem failed!",
            SET_DLSYM_PTR(dlopen("libSDL3.so", RTLD_NOLOAD), SDL_SetError);
            if (SDL_SetError_p) SDL_SetError_p("Failed to load SDL launcher integration android-side. This is not an SDL bug, please contact the launcher developer.");
            return false;
            );

    // Just in case of bozo
    jint safeFlags;
    if (flags > INT32_MAX) {
        safeFlags = -1;
    } else safeFlags = (jint)flags;

    notifyLauncher(dvm_env, NOTIF_TYPE_SDL, (int[]){ACTION_INIT_LAUNCHER_INTEGRATION, safeFlags}, 2);

    // This is the normal for the launcher, the default in SDL is false.
    SET_DLSYM_PTR(dlopen("libSDL3.so", RTLD_NOLOAD), SDL_SetHint);
    if (SDL_SetHint_p) SDL_SetHint_p("SDL_RETURN_KEY_HIDES_IME", "true");
    // FIXME: MobileGlues has issues with passing in the proper EGL params to make this work
    const char *egl = getenv("POJAVEXEC_EGL");
    if (egl && strcmp(egl, "libmobileglues.so") == 0) {
        SDL_SetHint_p("SDL_OPENGL_FORCE_SRGB_FRAMEBUFFER", "0");
    }

    // Call original func after doing all the needed setup
    bool r = BYTEHOOK_CALL_PREV(custom_SDL_InitSubSystem_Func, SDL_InitSubSystem_t, flags);
    if (!r){
        SET_DLSYM_PTR(dlopen("libSDL3.so", RTLD_NOLOAD), SDL_GetError);
        LOGI("Amethyst-Android: SDL_InitSubsystem Error: %s", SDL_GetError_p());
    }
    BYTEHOOK_POP_STACK();
    return r;
}

//// This doesn't work because lwjgl doesn't use plt/got to access the bindings, fml
//static bool custom_SDL_SetTextInputArea_Func(SDL_Window *window, const SDL_Rect *rect, int cursor) {
//    TRY_ATTACH_ENV(SDL_GetTextInputArea);
//    notifyLauncher(dvm_env, NOTIF_TYPE_SDL, (int[]) {
//        ACTION_SEND_TEXTBOX_RECT,
//        rect->x, rect->y, rect->x + rect->w, rect->y + rect->h, cursor
//    }, 6);
//    int r = BYTEHOOK_CALL_PREV(custom_SDL_SetTextInputArea_Func, SDL_SetTextInputArea_t, window, rect, cursor);
//    BYTEHOOK_POP_STACK();
//    return r;
//}

/*
 * Tracked handle lists
 */
typedef struct joystick_node {
    SDL_Joystick *handle;
    struct joystick_node *next;
} joystick_node_t;

typedef struct gamepad_node {
    SDL_Gamepad *handle;
    struct gamepad_node *next;
} gamepad_node_t;

static pthread_mutex_t g_sdl_handles_mutex =
        PTHREAD_MUTEX_INITIALIZER;

static joystick_node_t *g_joysticks = NULL;
static gamepad_node_t *g_gamepads = NULL;

static int g_joystick_count = 0;
static int g_gamepad_count = 0;
static int g_active_sdl_device_count = 0;

/*
 * Called when the first SDL joystick/gamepad becomes active.
 */
static void on_sdl_input_active(void)
{
    LOGI("SDL controller integration active");
    TRY_ATTACH_ENV(dvm_env, pojav_environ->dalvikJavaVMPtr, "SDL_InitSubSystem failed!",
            SET_DLSYM_PTR(dlopen("libSDL3.so", RTLD_NOLOAD), SDL_SetError);
            if (SDL_SetError_p) SDL_SetError_p("Failed to load SDL launcher integration android-side. This is not an SDL bug, please contact the launcher developer.");
            return;
    );
    notifyLauncher(dvm_env, NOTIF_TYPE_SDL, (int[]){ACTION_INIT_CONTROLLER}, 1);

}

/*
 * Called when the last SDL joystick/gamepad becomes inactive.
 */
static void on_sdl_input_inactive(void)
{
    LOGI("SDL controller integration inactive");
    TRY_ATTACH_ENV(dvm_env, pojav_environ->dalvikJavaVMPtr, "SDL_InitSubSystem failed!",
            SET_DLSYM_PTR(dlopen("libSDL3.so", RTLD_NOLOAD), SDL_SetError);
            if (SDL_SetError_p) SDL_SetError_p("Failed to load SDL launcher integration android-side. This is not an SDL bug, please contact the launcher developer.");
            return;
    );
    notifyLauncher(dvm_env, NOTIF_TYPE_SDL, (int[]){ACTION_DEINIT_CONTROLLER}, 1);
}

/*
 * Joystick tracking
 */
static void track_joystick(SDL_Joystick *joystick)
{
    joystick_node_t *node;
    int became_active = 0;

    if (joystick == NULL)
        return;

    node = malloc(sizeof(*node));
    if (node == NULL) {
        LOGI("Failed to allocate joystick tracking node");
        return;
    }

    node->handle = joystick;

    pthread_mutex_lock(&g_sdl_handles_mutex);

    node->next = g_joysticks;
    g_joysticks = node;

    g_joystick_count++;

    if (g_active_sdl_device_count == 0)
        became_active = 1;

    g_active_sdl_device_count++;

    pthread_mutex_unlock(&g_sdl_handles_mutex);

    if (became_active)
        on_sdl_input_active();
}

static void untrack_joystick(SDL_Joystick *joystick)
{
    joystick_node_t **current;
    int became_inactive = 0;

    if (joystick == NULL)
        return;

    pthread_mutex_lock(&g_sdl_handles_mutex);

    current = &g_joysticks;

    while (*current != NULL) {
        if ((*current)->handle == joystick) {
            joystick_node_t *removed = *current;

            *current = removed->next;
            free(removed);

            if (g_joystick_count > 0)
                g_joystick_count--;

            if (g_active_sdl_device_count > 0)
                g_active_sdl_device_count--;

            if (g_active_sdl_device_count == 0)
                became_inactive = 1;

            break;
        }

        current = &(*current)->next;
    }

    pthread_mutex_unlock(&g_sdl_handles_mutex);

    if (became_inactive)
        on_sdl_input_inactive();
}

/*
 * Gamepad tracking
 */
static void track_gamepad(SDL_Gamepad *gamepad)
{
    gamepad_node_t *node;
    int became_active = 0;

    if (gamepad == NULL)
        return;

    node = malloc(sizeof(*node));
    if (node == NULL) {
        LOGI("Failed to allocate gamepad tracking node");
        return;
    }

    node->handle = gamepad;

    pthread_mutex_lock(&g_sdl_handles_mutex);

    node->next = g_gamepads;
    g_gamepads = node;

    g_gamepad_count++;

    if (g_active_sdl_device_count == 0)
        became_active = 1;

    g_active_sdl_device_count++;

    pthread_mutex_unlock(&g_sdl_handles_mutex);

    if (became_active)
        on_sdl_input_active();
}

static void untrack_gamepad(SDL_Gamepad *gamepad)
{
    gamepad_node_t **current;
    int became_inactive = 0;

    if (gamepad == NULL)
        return;

    pthread_mutex_lock(&g_sdl_handles_mutex);

    current = &g_gamepads;

    while (*current != NULL) {
        if ((*current)->handle == gamepad) {
            gamepad_node_t *removed = *current;

            *current = removed->next;
            free(removed);

            if (g_gamepad_count > 0)
                g_gamepad_count--;

            if (g_active_sdl_device_count > 0)
                g_active_sdl_device_count--;

            if (g_active_sdl_device_count == 0)
                became_inactive = 1;

            break;
        }

        current = &(*current)->next;
    }

    pthread_mutex_unlock(&g_sdl_handles_mutex);

    if (became_inactive)
        on_sdl_input_inactive();
}

/*
 * Hook functions
 */
static SDL_Joystick *
custom_SDL_OpenJoystick_Func(SDL_JoystickID instance_id)
{
    SDL_Joystick *result;

    LOGI("SDL_OpenJoystick(%d)", (int)instance_id);

    result = BYTEHOOK_CALL_PREV(
            custom_SDL_OpenJoystick_Func,
            SDL_OpenJoystick_t,
            instance_id
    );

    BYTEHOOK_POP_STACK();

    if (result != NULL) {
        track_joystick(result);

        LOGI(
                "Joystick opened: %p, active devices: %d",
                result,
                g_active_sdl_device_count
        );
    }

    return result;
}

static SDL_Gamepad *
custom_SDL_OpenGamepad_Func(SDL_JoystickID instance_id)
{
    SDL_Gamepad *result;

    LOGI("SDL_OpenGamepad(%d)", (int)instance_id);

    result = BYTEHOOK_CALL_PREV(
            custom_SDL_OpenGamepad_Func,
            SDL_OpenGamepad_t,
            instance_id
    );

    BYTEHOOK_POP_STACK();

    if (result != NULL) {
        track_gamepad(result);

        LOGI(
                "Gamepad opened: %p, active devices: %d",
                result,
                g_active_sdl_device_count
        );
    }

    return result;
}

static void
custom_SDL_CloseJoystick_Func(SDL_Joystick *joystick)
{
    LOGI("SDL_CloseJoystick(%p)", joystick);

    BYTEHOOK_CALL_PREV(
            custom_SDL_CloseJoystick_Func,
            SDL_CloseJoystick_t,
            joystick
    );

    BYTEHOOK_POP_STACK();

    untrack_joystick(joystick);

    LOGI(
            "Joystick closed: %p, active devices: %d",
            joystick,
            g_active_sdl_device_count
    );
}

static void
custom_SDL_CloseGamepad_Func(SDL_Gamepad *gamepad)
{
    LOGI("SDL_CloseGamepad(%p)", gamepad);

    BYTEHOOK_CALL_PREV(
            custom_SDL_CloseGamepad_Func,
            SDL_CloseGamepad_t,
            gamepad
    );

    BYTEHOOK_POP_STACK();

    untrack_gamepad(gamepad);

    LOGI(
            "Gamepad closed: %p, active devices: %d",
            gamepad,
            g_active_sdl_device_count
    );
}

void create_sdl_hooks(bytehook_hook_all_t bytehook_hook_all_p) {
    bytehook_hook_all_p(NULL, "SDL_LoadFunction", &custom_SDL_LoadFunction_Func, NULL, NULL);
    // Don't set callee_path_name to anything besides NULL or else it won't be able to find the symbol
    bytehook_stub_t stub_SDL_InitSubSystem = bytehook_hook_all_p(NULL, "SDL_InitSubSystem", &custom_SDL_InitSubSystem_Func, NULL, NULL);
    bytehook_stub_t stub_SDL_OpenJoystick = bytehook_hook_all_p(NULL, "SDL_OpenJoystick", &custom_SDL_OpenJoystick_Func, NULL, NULL);
    bytehook_stub_t stub_SDL_OpenGamepad  = bytehook_hook_all_p(NULL, "SDL_OpenGamepad",  &custom_SDL_OpenGamepad_Func,  NULL, NULL);
    bytehook_stub_t stub_SDL_CloseJoystick = bytehook_hook_all_p(NULL, "SDL_CloseJoystick", &custom_SDL_CloseJoystick_Func, NULL, NULL);
    bytehook_stub_t stub_SDL_CloseGamepad  = bytehook_hook_all_p(NULL, "SDL_CloseGamepad",  &custom_SDL_CloseGamepad_Func,  NULL, NULL);
    LOGI("Successfully initialized SDL hook, stub: %p\n", stub_SDL_InitSubSystem);
}
