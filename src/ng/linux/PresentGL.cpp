// Linux presentation of the retained XRender surface without CPU readback.
#include <GL/glx.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

struct Presenter {
    Display* display;
    GLXContext context;
    GLXFBConfig config;
    PFNGLXBINDTEXIMAGEEXTPROC bind;
    PFNGLXRELEASETEXIMAGEEXTPROC release;
    bool inverted;
    bool disabled;
    GLuint texture;
    Pixmap backing;
    GLXPixmap source;
    int width, height;
};

static bool InitPresenter(Presenter* p, Window window) {
    Display* d = p->display;
    XWindowAttributes a{};
    if (!XGetWindowAttributes(d, window, &a) || a.depth != 24) return false;
    int screen = XScreenNumberOfScreen(a.screen);
    auto extensions = glXQueryExtensionsString(d, screen);
    if (!extensions || !strstr(extensions, "GLX_EXT_texture_from_pixmap")) return false;
    p->bind = (PFNGLXBINDTEXIMAGEEXTPROC)glXGetProcAddress((const GLubyte*)"glXBindTexImageEXT");
    p->release = (PFNGLXRELEASETEXIMAGEEXTPROC)glXGetProcAddress((const GLubyte*)"glXReleaseTexImageEXT");
    if (!p->bind || !p->release) return false;
    int count = 0;
    int attrs[] = {GLX_DRAWABLE_TYPE,
                   GLX_PIXMAP_BIT,
                   GLX_BIND_TO_TEXTURE_RGB_EXT,
                   True,
                   GLX_ALPHA_SIZE,
                   0,
                   GLX_RED_SIZE,
                   8,
                   GLX_GREEN_SIZE,
                   8,
                   GLX_BLUE_SIZE,
                   8,
                   None};
    auto configs = glXChooseFBConfig(d, screen, attrs, &count);
    for (int i = 0; i < count; ++i) {
        int targets = 0, alpha = 0, inverted = 0, red = 0;
        glXGetFBConfigAttrib(d, configs[i], GLX_RED_SIZE, &red);
        if (red != 8) continue;
        glXGetFBConfigAttrib(d, configs[i], GLX_BIND_TO_TEXTURE_TARGETS_EXT, &targets);
        glXGetFBConfigAttrib(d, configs[i], GLX_ALPHA_SIZE, &alpha);
        if (alpha || !(targets & GLX_TEXTURE_2D_BIT_EXT)) continue;
        glXGetFBConfigAttrib(d, configs[i], GLX_Y_INVERTED_EXT, &inverted);
        p->inverted = inverted != 0;
        p->config = configs[i];
        break;
    }
    XFree(configs);
    if (!p->config) return false;
    XVisualInfo match{};
    match.visualid = XVisualIDFromVisual(a.visual);
    auto vi = XGetVisualInfo(d, VisualIDMask, &match, &count);
    if (!vi) return false;
    int dbl = 0;
    if (!glXGetConfig(d, vi, GLX_DOUBLEBUFFER, &dbl) && dbl) p->context = glXCreateContext(d, vi, nullptr, True);
    XFree(vi);
    if (!p->context || !glXIsDirect(d, p->context) || !glXMakeCurrent(d, window, p->context)) return false;
    auto renderer = (const char*)glGetString(GL_RENDERER);
    bool ok = renderer && !strstr(renderer, "llvmpipe") && !strstr(renderer, "softpipe");
    if (getenv("SUMATRA_FRAME_STATS") && renderer)
        fprintf(stderr, "GL renderer=%s inverted=%d\n", renderer, p->inverted);
    // Xwayland already schedules presentation through the compositor.
    // Waiting for a second vblank can stall an occluded reader on the UI thread.
    if (getenv("WAYLAND_DISPLAY") && strstr(extensions, "GLX_EXT_swap_control ")) {
        auto interval = (PFNGLXSWAPINTERVALEXTPROC)glXGetProcAddress((const GLubyte*)"glXSwapIntervalEXT");
        if (interval) interval(d, window, 0);
    }
    glGenTextures(1, &p->texture);
    glBindTexture(GL_TEXTURE_2D, p->texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glEnable(GL_TEXTURE_2D);
    glXMakeCurrent(d, None, nullptr);
    return ok;
}

extern "C" bool LinuxPresentGL(void** slot, void* display, unsigned long window, unsigned long pixmap, int w, int h) {
    auto* p = (Presenter*)*slot;
    auto* d = (Display*)display;
    if (!p) {
        p = new Presenter{};
        *slot = p;
        p->display = d;
        p->disabled = !InitPresenter(p, window);
        if (getenv("SUMATRA_FRAME_STATS")) fprintf(stderr, "GL enabled=%d\n", !p->disabled);
    }
    if (p->disabled) return false;
    if (glXGetCurrentContext() != p->context && !glXMakeCurrent(d, window, p->context)) return false;
    int attrs[] = {GLX_TEXTURE_TARGET_EXT, GLX_TEXTURE_2D_EXT, GLX_TEXTURE_FORMAT_EXT, GLX_TEXTURE_FORMAT_RGB_EXT,
                   None};
    // The XRender backing is retained until resize. Only its contents change.
    if (p->backing != pixmap || p->width != w || p->height != h) {
        if (p->source) glXDestroyPixmap(d, p->source);
        p->source = glXCreatePixmap(d, p->config, pixmap, attrs);
        p->backing = pixmap;
        p->width = w;
        p->height = h;
    }
    GLXPixmap src = p->source;
    if (src) {
        glXWaitX();
        p->bind(d, src, GLX_FRONT_LEFT_EXT, nullptr);
        glViewport(0, 0, w, h);
        float top = p->inverted ? 0.f : 1.f;
        glBegin(GL_QUADS);
        glTexCoord2f(0, top);
        glVertex2f(-1, 1);
        glTexCoord2f(1, top);
        glVertex2f(1, 1);
        glTexCoord2f(1, 1.f - top);
        glVertex2f(1, -1);
        glTexCoord2f(0, 1.f - top);
        glVertex2f(-1, -1);
        glEnd();
        p->release(d, src, GLX_FRONT_LEFT_EXT);
        if (glGetError() == GL_NO_ERROR)
            glXSwapBuffers(d, window);
        else
            p->disabled = true;
    } else
        p->disabled = true;
    if (p->disabled) glXMakeCurrent(d, None, nullptr);
    return !p->disabled;
}

extern "C" void LinuxFreeGL(void* state) {
    auto* p = (Presenter*)state;
    if (!p) return;
    if (p->context && glXGetCurrentContext() == p->context) glXMakeCurrent(p->display, None, nullptr);
    if (p->source) glXDestroyPixmap(p->display, p->source);
    if (p->context) glXDestroyContext(p->display, p->context);
    delete p;
}
