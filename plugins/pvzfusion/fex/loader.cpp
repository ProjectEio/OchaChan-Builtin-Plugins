// Thin library inside Ocha's nativeLibraryDir. No guest code or FEX core is
// included here. Unity loads this library by its conventional Android name.
#include <jni.h>
#include <cstdint>
#include <dlfcn.h>
#include <android/log.h>
#include <atomic>

static std::atomic<void *> runtime;
extern "C" JNIEXPORT jboolean JNICALL
Java_dev_ocha_FusionActivity_prepare(JNIEnv *env,jclass cls,jstring path,jstring data,jstring cacheDir,jobject snapshot) {
    if (!path || runtime.load()) return JNI_FALSE;
    const char *file=env->GetStringUTFChars(path,nullptr);
    if(!file) return JNI_FALSE;
    void *guest=dlopen(file, RTLD_LAZY | RTLD_LOCAL);
    env->ReleaseStringUTFChars(path,file);
    if(!guest) {
        __android_log_print(ANDROID_LOG_ERROR,"Fusion64","Cannot open plugin: %s",dlerror());
        return JNI_FALSE;
    }
    using Begin=jboolean (*)(JNIEnv *,jclass,jstring,jstring,jobject);
    auto begin=reinterpret_cast<Begin>(dlsym(guest,"pvzfusion_player_begin"));
    if (!begin || !begin(env,cls,data,cacheDir,snapshot)) { dlclose(guest); return JNI_FALSE; }
    runtime.store(guest,std::memory_order_release);
    return JNI_TRUE;
}

extern "C" JNIEXPORT void JNICALL
Java_dev_ocha_FusionActivity_flush(JNIEnv *,jclass) {
    auto *handle=runtime.load(std::memory_order_acquire);
    if(!handle) return;
    static auto fn=reinterpret_cast<void (*)()>(dlsym(handle,"pvzfusion_player_flush"));
    if(fn) fn();
}

extern "C" JNIEXPORT jint JNICALL
Java_dev_ocha_FusionActivity_status(JNIEnv *,jclass) {
    auto *handle=runtime.load(std::memory_order_acquire);
    if(!handle) return -1;
    static auto read=reinterpret_cast<int (*)()>(dlsym(handle,"pvzfusion_player_status"));
    return read?read():-1;
}

#define API extern "C" __attribute__((visibility("default"))) uint64_t
#define LOAD(name, ...) \
    auto *handle=runtime.load(std::memory_order_acquire); \
    if (!handle) return 0; \
    static auto target=reinterpret_cast<decltype(&il2cpp_##name)>(dlsym(handle,"il2cpp_" #name)); \
    if (!target) return 0; \
    return target(__VA_ARGS__);
#define FORWARD0(n) API il2cpp_##n() { LOAD(n) }
#define FORWARD1(n) API il2cpp_##n(uint64_t a) { LOAD(n,a) }
#define FORWARD2(n) API il2cpp_##n(uint64_t a,uint64_t b) { LOAD(n,a,b) }
#define FORWARD3(n) API il2cpp_##n(uint64_t a,uint64_t b,uint64_t c) { LOAD(n,a,b,c) }
#define FORWARD4(n) API il2cpp_##n(uint64_t a,uint64_t b,uint64_t c,uint64_t d) { LOAD(n,a,b,c,d) }
#define FORWARD5(n) API il2cpp_##n(uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e) { LOAD(n,a,b,c,d,e) }
#include "exports.inl"
FORWARD1(set_memory_callbacks)
FORWARD1(alloc)
FORWARD1(free)
FORWARD1(string_length)
FORWARD1(array_length)
FORWARD1(method_get_param_count)
