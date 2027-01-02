#include "app/surface.hpp"

#include "omsi/logger.hpp"

#include <dlfcn.h>
#include <chrono>

namespace feditor {
using Clock = std::chrono::steady_clock;
// Tells the screen how many pictures a second come (from Android 11 on): one of 120 Hz goes down to 60, and lasts longer
void rate(ANativeWindow* w, int fps) {
    using F = std::int32_t (*)(ANativeWindow*, float, std::int8_t);
    static const auto f = reinterpret_cast<F>(dlsym(RTLD_DEFAULT, "ANativeWindow_setFrameRate"));
    if (f && w) (void)f(w, static_cast<float>(fps), 0);
}

Screen::Screen(App& app) : app_(app) {
    t_ = std::thread([this] { run(); });
}
Screen::~Screen() {
    {
        std::lock_guard lk(mu_);
        stop_ = true;
    }
    cv_.notify_all();
    t_.join();
}
void Screen::window(ANativeWindow* w) {
    std::unique_lock lk(mu_);
    want_ = w, changed_ = true;
    cv_.notify_all();
    cv_.wait_for(lk, std::chrono::seconds(4), [&] { return !changed_; });
}
void Screen::wake() {
    {
        std::lock_guard lk(mu_);
        woken_ = true;
    }
    cv_.notify_all();
}
void Screen::touch(Touch t) {
    t.x *= share_, t.y *= share_;
    app_.touch(t);
    wake();
}
bool Screen::context() {
    d_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(d_, nullptr, nullptr)) return false;
    EGLint n = 0;
    EGLint version = 3;
    for (const EGLint depth : {24, 16, 24 | 64, 16 | 64}) { // (64: OpenGL ES 2, where there is no other)
        version = depth & 64 ? 2 : 3;
        const EGLint want[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, version == 2 ? EGL_OPENGL_ES2_BIT : EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, depth & 63, EGL_NONE};
        const EGLint v[] = {EGL_CONTEXT_CLIENT_VERSION, version, EGL_NONE};
        if (eglChooseConfig(d_, want, &c_, 1, &n) && n && (x_ = eglCreateContext(d_, c_, EGL_NO_CONTEXT, v)) != EGL_NO_CONTEXT) break;
    }
    if (!n) return false;
    const EGLint one[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
    none_ = eglCreatePbufferSurface(d_, c_, one);
    return x_ != EGL_NO_CONTEXT && eglMakeCurrent(d_, none_, none_, x_);
}
bool Screen::take(ANativeWindow* w) {
    if (s_ != EGL_NO_SURFACE) {
        eglMakeCurrent(d_, none_, none_, x_);
        eglDestroySurface(d_, s_);
        s_ = EGL_NO_SURFACE;
    }
    if (!w) return true;
    // the picture is drawn smaller than the screen, and the phone's own scaler makes it fit
    ANativeWindow_setBuffersGeometry(w, 0, 0, 0);
    const float k = app_.pixels();
    const int iw = std::max(1, static_cast<int>(static_cast<float>(ANativeWindow_getWidth(w)) * k)), ih = std::max(1, static_cast<int>(static_cast<float>(ANativeWindow_getHeight(w)) * k));
    EGLint format = 0;
    eglGetConfigAttrib(d_, c_, EGL_NATIVE_VISUAL_ID, &format);
    ANativeWindow_setBuffersGeometry(w, iw, ih, format);
    s_ = eglCreateWindowSurface(d_, c_, w, nullptr);
    if (s_ == EGL_NO_SURFACE || !eglMakeCurrent(d_, s_, s_, x_)) {
        omsi::log::error("no drawing surface: " + std::to_string(eglGetError()));
        return false;
    }
    eglSwapInterval(d_, 1);
    share_ = k;
    app_.size(iw, ih);
    return true;
}
void Screen::run() {
    std::string error;
    bool gl = context() && app_.gl_start(error);
    if (!gl) omsi::log::error("OpenGL ES did not start: " + error + " " + std::to_string(eglGetError()));
    else omsi::log::info(std::string("gl: ") + reinterpret_cast<const char*>(glGetString(GL_RENDERER)) + ", " + reinterpret_cast<const char*>(glGetString(GL_VERSION)));
    app_.serve(true, [this] { wake(); });
    ANativeWindow* w = nullptr;
    float k = 0;
    int fps = 0;
    auto last = Clock::now(), next = last;
    for (;;) {
        {
            std::unique_lock lk(mu_);
            if (stop_) break;
            if (changed_) {
                w = want_;
                lk.unlock();
                const bool ok = gl && take(w);
                lk.lock();
                if (!ok) w = nullptr;
                k = app_.pixels(), fps = 0;
                changed_ = false;
                cv_.notify_all();
            }
            woken_ = false;
        }
        app_.work();
        if (w && app_.pixels() != k) k = app_.pixels(), take(w);
        if (w) {
            const auto now = Clock::now();
            app_.frame(std::min(0.1f, std::chrono::duration<float>(now - last).count()), 0);
            last = now;
            if (!eglSwapBuffers(d_, s_)) {
                const auto e = eglGetError();
                omsi::log::warn("picture not shown: " + std::to_string(e));
                if (e == EGL_CONTEXT_LOST) { // the phone took the card's memory (sleep, another app)
                    app_.lost();
                    gl = context() && app_.gl_start(error) && take(w);
                }
                if (!gl || e == EGL_BAD_SURFACE || e == EGL_BAD_NATIVE_WINDOW) w = nullptr;
            }
        }
        std::unique_lock lk(mu_);
        if (stop_ || changed_) continue;
        if (!w) cv_.wait(lk, [&] { return stop_ || changed_ || woken_; });
        else if (lk.unlock(); app_.busy()) {
            if (fps != app_.fps_wanted()) rate(w, fps = app_.fps_wanted());
            const auto picture = std::chrono::microseconds(1000000 / fps);
            next = std::max<Clock::time_point>(next + picture, Clock::now() - picture);
            std::this_thread::sleep_until(next - std::chrono::milliseconds(2)); // (the screen's own beat does the rest)
        } else { // nothing moves: a few pictures a second are enough
            lk.lock();
            cv_.wait_for(lk, std::chrono::milliseconds(300), [&] { return stop_ || changed_ || woken_; });
            next = last = Clock::now();
        }
    }
    app_.serve(false);
    if (gl) app_.gl_stop();
    take(nullptr);
    eglMakeCurrent(d_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (none_ != EGL_NO_SURFACE) eglDestroySurface(d_, none_);
    if (x_ != EGL_NO_CONTEXT) eglDestroyContext(d_, x_);
}
} // namespace feditor
