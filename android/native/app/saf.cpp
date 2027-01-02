#include "app/saf.hpp"

namespace feditor {
namespace {
JavaVM* g_vm = nullptr;
jclass g_saf = nullptr;
jmethodID g_open, g_create, g_remove, g_rename;
struct Attached {
    bool mine = false;
    ~Attached() {
        if (mine) g_vm->DetachCurrentThread();
    }
};
struct Str {
    JNIEnv* e;
    jstring s;
    Str(JNIEnv* env, const std::string& t) : e(env), s(nullptr) { // (bytes: NewStringUTF takes no 4-byte letters)
        const auto cls = e->FindClass("java/lang/String");
        static const jmethodID make = e->GetMethodID(cls, "<init>", "([BLjava/lang/String;)V");
        const auto b = e->NewByteArray(static_cast<jsize>(t.size()));
        e->SetByteArrayRegion(b, 0, static_cast<jsize>(t.size()), reinterpret_cast<const jbyte*>(t.data()));
        const auto u = e->NewStringUTF("UTF-8");
        s = static_cast<jstring>(e->NewObject(cls, make, b, u));
        e->DeleteLocalRef(u), e->DeleteLocalRef(b), e->DeleteLocalRef(cls);
    }
    ~Str() { e->DeleteLocalRef(s); }
};
std::string text(JNIEnv* e, jobject o) {
    if (!o) return {};
    const auto b = static_cast<jbyteArray>(o);
    std::string t(static_cast<std::size_t>(e->GetArrayLength(b)), '\0');
    e->GetByteArrayRegion(b, 0, static_cast<jsize>(t.size()), reinterpret_cast<jbyte*>(t.data()));
    e->DeleteLocalRef(o);
    return t;
}
bool threw(JNIEnv* e) {
    if (!e->ExceptionCheck()) return false;
    e->ExceptionClear();
    return true;
}
struct Saf : vfs::Provider {
    bool paths;
    explicit Saf(bool p) : paths(p) {}
    int open(const std::string& id, const char* mode) override {
        auto* e = jni_here();
        const Str i(e, id), m(e, mode);
        const int fd = e->CallStaticIntMethod(g_saf, g_open, i.s, m.s);
        return threw(e) ? -1 : fd;
    }
    std::string create(const std::string& parent, const std::string& name, bool dir) override {
        auto* e = jni_here();
        const Str p(e, parent), n(e, name);
        const auto r = e->CallStaticObjectMethod(g_saf, g_create, p.s, n.s, static_cast<jboolean>(dir));
        return threw(e) ? std::string() : text(e, r);
    }
    bool remove(const std::string& id) override {
        auto* e = jni_here();
        const Str i(e, id);
        const bool ok = e->CallStaticBooleanMethod(g_saf, g_remove, i.s);
        return !threw(e) && ok;
    }
    std::string rename(const std::string& id, const std::string& name) override {
        auto* e = jni_here();
        const Str i(e, id), n(e, name);
        const auto r = e->CallStaticObjectMethod(g_saf, g_rename, i.s, n.s);
        return threw(e) ? std::string() : text(e, r);
    }
    std::string child_id(const std::string& parent, const std::string& name) override {
        if (!paths) return {};
        return parent.ends_with(':') || parent.ends_with('/') ? parent + name : parent + "/" + name;
    }
};
} // namespace
JNIEnv* jni_here() {
    JNIEnv* e = nullptr;
    if (g_vm->GetEnv(reinterpret_cast<void**>(&e), JNI_VERSION_1_6) == JNI_OK) return e;
    static thread_local Attached a;
    a.mine = g_vm->AttachCurrentThread(&e, nullptr) == JNI_OK;
    return e;
}
bool saf_start(JavaVM* vm, JNIEnv* e) {
    g_vm = vm;
    const auto c = e->FindClass("io/github/felixayram/feditor/Saf");
    if (!c) return false;
    g_saf = static_cast<jclass>(e->NewGlobalRef(c));
    g_open = e->GetStaticMethodID(g_saf, "open", "(Ljava/lang/String;Ljava/lang/String;)I");
    g_create = e->GetStaticMethodID(g_saf, "create", "(Ljava/lang/String;Ljava/lang/String;Z)[B");
    g_remove = e->GetStaticMethodID(g_saf, "remove", "(Ljava/lang/String;)Z");
    g_rename = e->GetStaticMethodID(g_saf, "rename", "(Ljava/lang/String;Ljava/lang/String;)[B");
    return g_open && g_create && g_remove && g_rename;
}
std::shared_ptr<vfs::Provider> saf_provider(bool p) { return std::make_shared<Saf>(p); }
} // namespace feditor
