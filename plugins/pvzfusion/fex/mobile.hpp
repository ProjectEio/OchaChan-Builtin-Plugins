#pragma once
#include "win64.hpp"
#include <atomic>
#include <string_view>

namespace fusion64 {
// The Android Player asks for two OS audio callbacks that Unity strips
// from Windows players. Expose those two entry points only to the Android
// scripting API. None of these handles is a managed object or guest method.
struct MobileAudio {
    static inline const char type[]="Mobile";
    static inline const char query[]="InvokeIsStopAudioOutputOnMuteEnabled";
    static inline const char notify[]="InvokeOnMuteStateChanged";
    std::atomic<uintptr_t> parent{0};
    std::atomic<bool> muted{false};
    static uintptr_t id(const char *p) { return reinterpret_cast<uintptr_t>(p); }
    static bool owns(uintptr_t value) {
        return value==id(type) || value==id(query) || value==id(notify);
    }
    static uintptr_t coreType(WinRuntime &game,const char *name) {
        uintptr_t image=0, result=0;
        return game.invoke("il2cpp_get_corlib",{},image) && image &&
               game.invoke("il2cpp_class_from_name",{image,id("System"),id(name)},result)
            ? result : 0;
    }
    uint64_t dispatch(WinRuntime &game,std::string_view name,const std::array<uint64_t,5> &p) {
        const auto key=p[0];
#ifdef FUSION_DIAGNOSTICS
        guestNote("Android audio %s %.*s",reinterpret_cast<const char *>(key),int(name.size()),name.data());
#endif
        if(name=="il2cpp_class_get_name" || name=="il2cpp_method_get_name") return key;
        if(name=="il2cpp_class_get_namespace") return id("UnityEngine");
        if(name=="il2cpp_class_get_declaring_type") return parent.load();
        if(name=="il2cpp_class_get_image") return *reinterpret_cast<uintptr_t *>(parent.load());
        if(name=="il2cpp_class_get_methods" && p[1]) {
            auto &iter=*reinterpret_cast<uintptr_t *>(p[1]);
            if(!iter) return iter=id(query);
            if(iter==id(query)) return iter=id(notify);
            return 0;
        }
        if(name=="il2cpp_class_get_method_from_name" && p[1]) {
            std::string_view method=reinterpret_cast<const char *>(p[1]);
            if(method==query) return id(query);
            if(method==notify) return id(notify);
            return 0;
        }
        if(name=="il2cpp_method_get_declaring_type" || name=="il2cpp_method_get_class") return id(type);
        if(name=="il2cpp_method_get_flags") {
            if(p[1]) *reinterpret_cast<uint32_t *>(p[1])=0;
            return 0x11; // private static
        }
        if(name=="il2cpp_method_get_param_count") return key==id(notify);
        if(name=="il2cpp_method_get_param" || name=="il2cpp_method_get_return_type") {
            auto cls=coreType(game,name=="il2cpp_method_get_return_type" && key==id(notify)?"Void":"Boolean");
            return cls ? cls+32 : 0;
        }
        if(name=="il2cpp_runtime_invoke" && !p[1]) {
            if(p[3]) *reinterpret_cast<uintptr_t *>(p[3])=0;
            if(key==id(notify)) {
                if(p[2]) {
                    auto arg=*reinterpret_cast<const uint8_t **>(p[2]);
                    if(arg) muted.store(*arg!=0);
                }
                return 0;
            }
            if(key==id(query)) {
                const uint8_t stopOnMute=0;
                auto cls=coreType(game,"Boolean");
                uintptr_t result=0;
                if(cls && game.invoke("il2cpp_value_box",{cls,uintptr_t(&stopOnMute)},result))
                    return result;
            }
        }
        return 0;
    }
};
} // namespace fusion64
