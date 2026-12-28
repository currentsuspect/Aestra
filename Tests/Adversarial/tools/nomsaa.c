// QA-only LD_PRELOAD shim (not production code): Xvfb's GLX offers no multisample or sRGB visuals,
// so drop those two requests to let the real app open a window for testing. See QA-009.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <SDL2/SDL.h>
int SDL_GL_SetAttribute(SDL_GLattr attr, int value) {
    static int (*real)(SDL_GLattr, int) = 0;
    if (!real) real = (int (*)(SDL_GLattr, int))dlsym(RTLD_NEXT, "SDL_GL_SetAttribute");
    if (attr == SDL_GL_MULTISAMPLEBUFFERS || attr == SDL_GL_MULTISAMPLESAMPLES || attr == SDL_GL_FRAMEBUFFER_SRGB_CAPABLE) value = 0;
    return real(attr, value);
}
