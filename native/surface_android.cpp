#include "engine.hpp"
#include <android/native_window_jni.h>
#include <jni.h>

extern "C" JNIEXPORT void JNICALL Java_dev_ocha_MainActivity_nativeSetSurface(
    JNIEnv *env, jclass, jlong sessionId, jobject surface, jint width, jint height) {
    if (!surface) {
        ocha::setSessionSurface(sessionId, {}, 0, 0);
        return;
    }
    if (width <= 0 || height <= 0) return;
    if (auto *window = ANativeWindow_fromSurface(env, surface)) {
        ocha::setSessionSurface(sessionId, std::shared_ptr<ANativeWindow>(window, ANativeWindow_release),
                                static_cast<unsigned>(width), static_cast<unsigned>(height));
    }
}
