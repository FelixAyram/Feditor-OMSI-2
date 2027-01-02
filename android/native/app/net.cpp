// The generator's downloads, through Net.java (Android's own HTTPS)
#include "app/net.hpp"
#include "app/saf.hpp"
#include "gen/gen.hpp"

#include <exception>

namespace feditor {
namespace {
jclass g_net = nullptr;
jmethodID g_fetch, g_country;
struct Call {
    const gen::Request& r;
    std::exception_ptr threw; // (an exception does not go through Java)
};
std::string text(JNIEnv* e, jbyteArray a, jsize n = -1) {
    if (!a) return {};
    std::string s(static_cast<std::size_t>(n < 0 ? e->GetArrayLength(a) : n), '\0');
    e->GetByteArrayRegion(a, 0, static_cast<jsize>(s.size()), reinterpret_cast<jbyte*>(s.data()));
    return s;
}
jbyteArray bytes(JNIEnv* e, const std::string& s) {
    const auto a = e->NewByteArray(static_cast<jsize>(s.size()));
    if (a) e->SetByteArrayRegion(a, 0, static_cast<jsize>(s.size()), reinterpret_cast<const jbyte*>(s.data()));
    return a;
}
struct Frame { // (these threads live long: what was made for a call goes with it)
    JNIEnv* e;
    explicit Frame(JNIEnv* env) : e(env) { e->PushLocalFrame(16); }
    ~Frame() { e->PopLocalFrame(nullptr); }
};
} // namespace
bool net_start(JNIEnv* e) {
    const auto c = e->FindClass("io/github/felixayram/feditor/Net");
    if (!c) return false;
    g_net = static_cast<jclass>(e->NewGlobalRef(c));
    g_fetch = e->GetStaticMethodID(g_net, "fetch", "([B[B[B[BJ)[B"), g_country = e->GetStaticMethodID(g_net, "country", "([B)[B");
    gen::country = [](const std::string& cc) {
        auto* j = jni_here();
        const Frame f(j);
        const auto r = static_cast<jbyteArray>(j->CallStaticObjectMethod(g_net, g_country, bytes(j, cc)));
        if (j->ExceptionCheck()) return j->ExceptionClear(), std::string();
        return text(j, r);
    };
    return g_fetch && g_country;
}
std::string gen::fetch(const Request& r) {
    auto* e = jni_here();
    const Frame f(e);
    Call c{r, {}};
    const auto said = static_cast<jbyteArray>(e->CallStaticObjectMethod(g_net, g_fetch, bytes(e, r.method), bytes(e, r.url), bytes(e, r.headers), r.body ? bytes(e, *r.body) : nullptr, reinterpret_cast<jlong>(&c)));
    if (e->ExceptionCheck()) return e->ExceptionClear(), "no memory for the download";
    if (c.threw) std::rethrow_exception(c.threw);
    return text(e, said);
}
} // namespace feditor
extern "C" JNIEXPORT void JNICALL Java_io_github_felixayram_feditor_Net_began(JNIEnv* e, jclass, jlong at, jint status, jbyteArray headers) {
    reinterpret_cast<feditor::Call*>(at)->r.began(status, feditor::text(e, headers));
}
extern "C" JNIEXPORT jboolean JNICALL Java_io_github_felixayram_feditor_Net_data(JNIEnv* e, jclass, jlong at, jbyteArray b, jint n) {
    auto& c = *reinterpret_cast<feditor::Call*>(at);
    try {
        const auto s = feditor::text(e, b, n);
        return c.r.take(s.data(), s.size());
    } catch (...) {
        c.threw = std::current_exception();
        return JNI_FALSE;
    }
}
