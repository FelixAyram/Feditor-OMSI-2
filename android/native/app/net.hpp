#pragma once
#include <jni.h>
namespace feditor {
bool net_start(JNIEnv* e); // at the library's start: where the system's class loader knows the app's classes
}
