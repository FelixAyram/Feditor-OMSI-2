#pragma once
#include "vfs/vfs.hpp"

#include <jni.h>

namespace feditor {
// Files of the folder picked with Android's own picker: Java's Saf class opens them (documents have no path)
bool saf_start(JavaVM* vm, JNIEnv* env);
std::shared_ptr<vfs::Provider> saf_provider(bool ids_are_paths);
JNIEnv* jni_here(); // of this thread, attached for as long as it lives
} // namespace feditor
