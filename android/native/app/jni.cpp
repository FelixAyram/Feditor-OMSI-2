// What Java calls (Native.java)
#include "app/net.hpp"
#include "app/saf.hpp"
#include "app/surface.hpp"
#include "gen/cross.hpp"
#include "gen/gen.hpp"
#include "omsi/logger.hpp"

#include <android/native_window_jni.h>
#include <chrono>
#include <map>

using namespace feditor;
namespace {
std::unique_ptr<App> g_app;
std::unique_ptr<Screen> g_screen;
struct Scan {
    std::shared_ptr<vfs::Builder> b;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
};
std::string bytes(JNIEnv* e, jbyteArray a) {
    if (!a) return {};
    std::string s(static_cast<std::size_t>(e->GetArrayLength(a)), '\0');
    e->GetByteArrayRegion(a, 0, static_cast<jsize>(s.size()), reinterpret_cast<jbyte*>(s.data()));
    return s;
}
jbyteArray bytes(JNIEnv* e, const std::string& s) {
    const auto a = e->NewByteArray(static_cast<jsize>(s.size()));
    if (a) e->SetByteArrayRegion(a, 0, static_cast<jsize>(s.size()), reinterpret_cast<const jbyte*>(s.data()));
    return a;
}
std::shared_ptr<vfs::Provider> provider(jint kind) { return kind == 0 ? vfs::posix_provider() : saf_provider(kind == 1); }
double since(const Scan& s) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - s.t0).count(); }
} // namespace
#define FN(type, name) extern "C" JNIEXPORT type JNICALL Java_io_github_felixayram_feditor_Native_##name

extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM* vm, void*) {
    JNIEnv* e = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&e), JNI_VERSION_1_6) != JNI_OK || !saf_start(vm, e) || !net_start(e)) return JNI_ERR;
    return JNI_VERSION_1_6;
}
#ifdef FEDITOR_SIM
extern "C" void feditor_sim_context(void* vm, void* context);
#endif
FN(void, start)(JNIEnv* e, jclass, jobject app, jbyteArray files, jbyteArray cache, jint threads) {
    if (g_app) return;
#ifdef FEDITOR_SIM
    JavaVM* vm = nullptr; // (its sound asks Android for the speaker)
    e->GetJavaVM(&vm), feditor_sim_context(vm, e->NewGlobalRef(app));
#else
    (void)app;
#endif
    const fs::path f = bytes(e, files);
    omsi::log::init(f / "feditor.log");
    g_app = std::make_unique<App>(f, bytes(e, cache), threads);
    use_crossings(g_app->editor());
    g_screen = std::make_unique<Screen>(*g_app);
}
FN(jbyteArray, cmd)(JNIEnv* e, jclass, jbyteArray name, jbyteArray arg) {
    const auto n = bytes(e, name);
    if (n.rfind("gen_", 0) == 0) return bytes(e, gen::cmd(n, bytes(e, arg), vfs::k_omsi));
    return bytes(e, g_app->cmd(n, bytes(e, arg)));
}
FN(void, touch)(JNIEnv*, jclass, jint action, jint id, jfloat x, jfloat y, jdouble t) { g_screen->touch({static_cast<Touch::Action>(action), id, x, y, t}); }
FN(void, axes)(JNIEnv*, jclass, jfloat steer, jfloat throttle, jfloat brake) { g_app->axes(steer, throttle, brake); }
FN(void, key)(JNIEnv* e, jclass, jbyteArray action, jboolean down) { g_app->key(bytes(e, action), down); }
FN(void, surface)(JNIEnv* e, jclass, jobject surface) {
    static ANativeWindow* was = nullptr;
    ANativeWindow* const w = surface ? ANativeWindow_fromSurface(e, surface) : nullptr;
    g_screen->window(w);
    if (was) ANativeWindow_release(was);
    was = w;
}
// kind: 0 paths (all-files access), 1 documents whose ids are paths, 2 other documents
FN(jlong, scanBegin)(JNIEnv* e, jclass, jint kind, jbyteArray root) { return reinterpret_cast<jlong>(new Scan{vfs::begin(provider(kind), bytes(e, root))}); }
FN(jint, scanRoot)(JNIEnv*, jclass, jlong h) { return static_cast<jint>(vfs::root(*reinterpret_cast<Scan*>(h)->b)); }
FN(void, scanPaths)(JNIEnv*, jclass, jlong h) { vfs::scan_posix(*reinterpret_cast<Scan*>(h)->b); }
// names and ids: separated by '\0'; meta: size, seconds, folder (0 / 1) of each. Returns the folders' nodes, in order
// (-1: two names that differ only in their capitals; the first one counts, as on Windows).
FN(jintArray, scanAdd)(JNIEnv* e, jclass, jlong h, jint dir, jbyteArray names, jbyteArray ids, jlongArray meta) {
    const auto n = bytes(e, names), i = bytes(e, ids);
    std::vector<jlong> m(static_cast<std::size_t>(e->GetArrayLength(meta)));
    e->GetLongArrayRegion(meta, 0, static_cast<jsize>(m.size()), m.data());
    std::vector<vfs::Listed> v(m.size() / 3);
    std::size_t a = 0, b = 0;
    for (std::size_t k = 0; k < v.size(); ++k) {
        v[k].name = n.c_str() + a, a += v[k].name.size() + 1;
        if (!i.empty()) v[k].id = i.c_str() + b, b += v[k].id.size() + 1;
        v[k].size = static_cast<std::uint64_t>(m[k * 3]), v[k].mtime = m[k * 3 + 1], v[k].dir = m[k * 3 + 2] != 0;
    }
    std::vector<jint> out;
    const auto made = vfs::add(*reinterpret_cast<Scan*>(h)->b, static_cast<vfs::NodeId>(dir), v);
    std::size_t k = 0;
    for (const auto& x : v)
        if (x.dir) {
            const bool is = k < made.size() && (x.id.empty() ? made[k].second.ends_with(x.name) : made[k].second == x.id);
            out.push_back(is ? static_cast<jint>(made[k++].first) : -1);
        }
    const auto r = e->NewIntArray(static_cast<jsize>(out.size()));
    e->SetIntArrayRegion(r, 0, static_cast<jsize>(out.size()), out.data());
    return r;
}
FN(jint, scanCount)(JNIEnv*, jclass, jlong h) { return static_cast<jint>(vfs::count(*reinterpret_cast<Scan*>(h)->b)); }
FN(void, scanEnd)(JNIEnv* e, jclass, jlong h, jbyteArray index, jboolean keep) {
    const std::unique_ptr<Scan> s(reinterpret_cast<Scan*>(h));
    if (!keep) return;
    vfs::save_index(*s->b, bytes(e, index));
    auto f = vfs::publish(s->b);
    const double t = since(*s);
    omsi::log::info("folder read: " + std::to_string(f.files) + " files in " + std::to_string(t) + " s");
    g_app->published(std::move(f), t);
}
FN(jboolean, scanLoad)(JNIEnv* e, jclass, jint kind, jbyteArray root, jbyteArray index) { // as it was the last time
    Scan s{vfs::begin(provider(kind), bytes(e, root))};
    if (!vfs::load_index(*s.b, bytes(e, index))) return false;
    auto f = vfs::publish(s.b);
    g_app->published(std::move(f), since(s));
    return true;
}
