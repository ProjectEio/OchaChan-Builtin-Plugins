#pragma once
#include "win64.hpp"
#include "nativecall.hpp"
#include "metadata.hpp"
#include "mobile.hpp"
#include <jni.h>
#include <atomic>

namespace fusion64 {
// Only the private player process owns an instance. FEX checks in the
// import test never create one, and mounting a game never calls prepare().
struct UnityBridge {
    WinRuntime game;
    MobileAudio audio;
    std::string data;
    std::string temp;
    std::unordered_map<std::string_view,uintptr_t> symbols;
    static constexpr size_t start=1024;
    struct Binding {
        std::string name;
        uintptr_t function=0;
        uint32_t simd=0;
#ifdef FUSION_DIAGNOSTICS
        std::atomic<uint32_t> calls{0};
#endif
    };
    std::unique_ptr<Binding[]> callbacks{new Binding[16384-start]};
    std::mutex registration;
    std::unordered_map<uintptr_t,size_t> known;
    std::atomic<size_t> count{0};
    std::atomic<bool> failed{false};
    std::atomic<bool> rendering{false};
    std::once_flag playerLoaded;
#ifdef FUSION_DIAGNOSTICS
    FILE *trace=nullptr;
    std::atomic<uint64_t> step{0};
    void log(const char *kind, std::string_view name, uintptr_t a,uintptr_t b) {
        const size_t n=++step;
        if (trace && (kind[0]!='a' || (name=="il2cpp_runtime_invoke" && n<2500000) ||
            (name.starts_with("il2cpp_gc_") && name!="il2cpp_gc_wbarrier_set_field" && name!="il2cpp_gc_alloc_fixed" && name!="il2cpp_gc_free_fixed") || name=="il2cpp_thread_attach" || name=="il2cpp_init" ||
            n%50000==0))
            fprintf(trace,"%lu %d %s %.*s %lx %lx\n",n,gettid(),kind,int(name.size()),name.data(),a,b);
    }
#else
    void log(const char *,std::string_view,uintptr_t,uintptr_t) {}
#endif
    uintptr_t bind(std::string_view name,uintptr_t fn) {
        if(!fn) return 0;
        std::lock_guard<std::mutex> guard(registration);
        auto found=known.find(fn);
        if(found!=known.end()) return Machine::gate(start+found->second);
        size_t idx=count.load(std::memory_order_relaxed);
        if(idx>=16384-start) { failed=true; return 0; }
        auto &slot=callbacks[idx];
        slot.name.assign(name);
        slot.function=fn;
        slot.simd=fpSlots(name);
        known.emplace(fn,idx);
        count.store(idx+1,std::memory_order_release);
        return Machine::gate(start+idx);
    }
    static bool host(void *owner,size_t index,HostCall &call) {
        auto &self=*static_cast<UnityBridge *>(owner);
        if(index<start || index-start>=self.count.load(std::memory_order_acquire)) return false;
        auto &binding=self.callbacks[index-start];
        const auto fn=binding.function;
        const auto &name=binding.name;
#ifdef FUSION_DIAGNOSTICS
        auto n=binding.calls.fetch_add(1,std::memory_order_relaxed);
        if(n<16) self.log("host",name,call[0],call[1]);
#endif
        if(name=="UnityEngine.Application::get_persistentDataPath" ||
           name=="UnityEngine.Application::get_temporaryCachePath" ||
           name=="UnityEngine.Application::get_dataPath") {
            const char *value=name.ends_with("persistentDataPath")?"C:/Saves":
                name.ends_with("temporaryCachePath")?"C:/Temp":"C:/PlantsVsZombiesRH_Data";
            return self.game.invoke("il2cpp_string_new",{uintptr_t(value)},call.result);
        }
        if(name=="il2cpp_set_find_plugin_callback") {
            using Find=const char *(*)(const char *);
            std::string path=narrow(call.ptr<char16_t>(0));
            auto result=reinterpret_cast<Find>(fn)(path.c_str());
            guestNote("Plugin query: %s -> %s",path.c_str(),result?result:"-");
            if(result) {
                static thread_local std::u16string resolved;
                resolved=wide(result);
                call.result=uintptr_t(resolved.c_str());
            }
        } else {
            NativeCall target;
            target.function=fn;
            target.prepare(call,binding.simd);
            invokeNative(&target);
            call.result=target.result;
            call.fpResult=target.fpResult;
        }
        return true;
    }
    bool prepare(std::span<const uint8_t> snapshot,const char *root) {
        temp=root;
        data=temp+"/il2cpp_data";
        for (const char *name : {"/Saves","/Temp","/PlantsVsZombiesRH_Data"}) {
            if(mkdir((temp+name).c_str(),0700) && errno!=EEXIST) return false;
        }
#ifdef FUSION_DIAGNOSTICS
        trace=fopen((temp+"/player.log").c_str(),"w");
        if(trace) setvbuf(trace,nullptr,_IOLBF,0);
#endif
        if(!game.open(snapshot,root)) return false;
        game.nativeOwner=this;
        game.native=host;
        if(!game.image.forEachExport([this](auto name,uint32_t rva) {
            symbols.emplace(name,game.image.base()+rva);
        })) return false;
        if (!game.boot()) return false;
        // Unity installs its own crash reporter while loading libunity.so.
        // Let it chain to Android, then put FEX first once Unity calls us.
        // Otherwise Unity treats a recovered JIT alignment fault as fatal.
        game.beforePlayerLoad();
        return true;
    }
    uint64_t dispatch(std::string_view name, std::array<uint64_t,5> p) {
        std::call_once(playerLoaded, [this] {
            if (!game.afterPlayerLoad()) {
                guestNote("Cannot install the FEX alignment handler");
                failed = true;
            }
        });
        if(failed || !game.enter()) {
            if (!failed) log("thread-failed",name,0,0);
            return 0;
        }
        Machine &cpu=WinRuntime::current->machine;
        const auto found=symbols.find(name);
        if(found==symbols.end()) return 0;
        if(MobileAudio::owns(p[0])) return audio.dispatch(game,name,p);
        log("api",name,p[0],p[1]);
#ifdef FUSION_DIAGNOSTICS
        if (trace && name=="il2cpp_runtime_invoke" && p[0] && step<2500000) {
            auto type=loadAt<uintptr_t>(p[0],32);
            fprintf(trace,"invoke %s.%s %lx\n",type?loadAt<const char *>(type,16):"-",loadAt<const char *>(p[0],24),loadAt<uintptr_t>(p[0])-game.image.base());
        }
#endif
        const bool nested=name=="il2cpp_class_get_nested_types" && p[1] &&
                          p[0] && p[0]==audio.parent.load();
        if(nested && loadAt<uintptr_t>(p[1])==MobileAudio::id(MobileAudio::type)) return 0;
        if(name=="il2cpp_runtime_invoke" && !p[0]) {
            // Deliver a real managed exception through Unity's exception slot.
            if(p[3]) {
                uintptr_t corlib=0, exception=0;
                if(game.invoke("il2cpp_get_corlib",{},corlib) && corlib &&
                   game.invoke("il2cpp_exception_from_name_msg",
                       {corlib,uintptr_t("System"),uintptr_t("MissingMethodException"),
                        uintptr_t("Android callback not present in Windows scripting metadata")},exception))
                    *reinterpret_cast<uintptr_t *>(p[3])=exception;
            }
            return 0;
        }
        if(name=="il2cpp_object_unbox" && !p[0]) {
            guestNote("Player attempted to unbox a missing return value");
            return 0;
        }
        auto handle=[&](unsigned i){ p[i]=bind(name,p[i]); };
        std::array<uint64_t,7> allocation{};
        if(name=="il2cpp_set_memory_callbacks") {
            if(!p[0]) return 0;
            game.setMemory(*reinterpret_cast<const MemoryCallbacks *>(p[0]));
            allocation=cpu.memoryCallbacks();
            p[0]=uintptr_t(allocation.data());
        } else if(name=="il2cpp_set_data_dir") p[0]=uintptr_t(data.c_str());
        else if(name=="il2cpp_set_temp_dir" || name=="il2cpp_set_config_dir") p[0]=uintptr_t(temp.c_str());
        else if(name=="il2cpp_add_internal_call") {
            auto *key=reinterpret_cast<const char *>(p[0]);
            if(!key || !p[1]) return 0;
            log("icall",key,p[1],0);
            p[1]=bind(key,p[1]);
        } else if(name=="il2cpp_register_log_callback" || name=="il2cpp_set_find_plugin_callback" ||
                  name=="il2cpp_gc_foreach_heap" || name=="il2cpp_gchandle_foreach_get_target" ||
                  name=="il2cpp_current_thread_walk_frame_stack" || name=="il2cpp_override_stack_backtrace" ||
                  name=="il2cpp_gc_set_external_allocation_tracker" || name=="il2cpp_gc_set_external_wbarrier_tracker" ||
                  name=="il2cpp_unity_set_android_network_up_state_func" || name=="il2cpp_class_for_each" ||
                  name=="il2cpp_profiler_install_allocation" || name=="il2cpp_profiler_install_fileio") handle(0);
        else if(name=="il2cpp_thread_walk_frame_stack" || name=="il2cpp_type_get_name_chunked" ||
                name=="il2cpp_profiler_install") handle(1);
        else if(name=="il2cpp_profiler_install_enter_leave" || name=="il2cpp_profiler_install_thread" ||
                name=="il2cpp_profiler_install_gc") { handle(0); handle(1); }
        else if(name=="il2cpp_unity_liveness_allocate_struct") { handle(2); handle(4); }
        Args args{p[0],p[1],p[2],p[3]};
        args.more={&p[4],1};
        if(!cpu.call(found->second,args,WinRuntime::needsRoots(name)) || game.failed()) {
            auto &exception=WinRuntime::current->managedException;
            if(exception && name=="il2cpp_runtime_invoke" && p[3]) {
                *reinterpret_cast<uintptr_t *>(p[3])=exception;
                exception=0;
                return 0;
            }
            guestNote("IL2CPP call failed: %.*s",int(name.size()),name.data());
            log("FAILED",name,cpu.state()->rip,cpu.state()->gregs[4]);
            if(!game.lastUnsupported.empty()) log("missing",game.lastUnsupported,0,0);
            failed=true;
            return 0;
        }
        if(!rendering.load(std::memory_order_relaxed) && name=="il2cpp_runtime_invoke" && p[0] &&
           std::string_view(loadAt<const char *>(p[0],24))=="InvokeOnBeforeRender")
            rendering.store(true,std::memory_order_release);
        if(name=="il2cpp_class_from_name" && cpu.rax && p[1] && p[2] &&
           std::string_view(reinterpret_cast<const char *>(p[2]))=="AudioSettings" &&
           std::string_view(reinterpret_cast<const char *>(p[1]))=="UnityEngine") audio.parent.store(cpu.rax);
        if(nested && !cpu.rax)
            return *reinterpret_cast<uintptr_t *>(p[1])=MobileAudio::id(MobileAudio::type);
        if(name=="il2cpp_init" || name=="il2cpp_init_utf16")
            guestNote("%.*s returned %d, %zu native entry points",int(name.size()),name.data(),int(cpu.rax),count.load());
        if(name=="il2cpp_resolve_icall" && cpu.rax>=Machine::gate(start)) {
            auto index=(cpu.rax-Machine::gate(start))/4;
            if(index<count.load()) return callbacks[index].function;
        }
        return cpu.rax;
    }
};
inline std::atomic<UnityBridge *> player{nullptr};
inline uint64_t unityCall(const char *name,std::array<uint64_t,5> slots={}) {
    auto *p=player.load(std::memory_order_acquire);
    if(!p) { errno=ENODEV; return 0; }
    return p->dispatch(name,slots);
}
} // namespace fusion64

extern "C" JNIEXPORT jboolean JNICALL
pvzfusion_player_begin(JNIEnv *env,jclass,jstring location,jobject snapshot) {
    using namespace fusion64;
    if(!snapshot || !location || player.load()) return JNI_FALSE;
    auto *bytes=static_cast<const uint8_t *>(env->GetDirectBufferAddress(snapshot));
    const auto size=env->GetDirectBufferCapacity(snapshot);
    if(!bytes || size!=62642176) return JNI_FALSE;
    auto *path=env->GetStringUTFChars(location,nullptr);
    if(!path) return JNI_FALSE;
    auto next=std::make_unique<UnityBridge>();
    const bool ok=next->prepare({bytes,size_t(size)},path);
    env->ReleaseStringUTFChars(location,path);
    if(!ok) return JNI_FALSE;
    player.store(next.release(),std::memory_order_release);
    return JNI_TRUE;
}

#define FUSION_API extern "C" __attribute__((visibility("default")))
FUSION_API int pvzfusion_player_status() {
    auto *p=fusion64::player.load(std::memory_order_acquire);
    if(!p || p->failed || p->game.failed()) return -1;
    return p->rendering ? 1 : 0;
}
#define FORWARD0(key) FUSION_API uint64_t il2cpp_##key() { return fusion64::unityCall(__func__); }
#ifdef FUSION_DIAGNOSTICS
#define CHECK_SCALAR(key,computed) do { \
    static thread_local uint32_t checked=0; \
    if(checked<32) { \
        auto expected=fusion64::unityCall(__func__,{a}); \
        ++checked; \
        if((std::string_view(#key).find("_is_")!=std::string_view::npos?uint8_t(expected):expected)!=(computed)) { \
            fusion64::guestNote("metadata mismatch " #key " %lx %lx",computed,expected); \
            return expected; \
        } \
    } \
} while (false)
#else
#define CHECK_SCALAR(key,computed) ((void)0)
#endif
#define FORWARD1(key) FUSION_API uint64_t il2cpp_##key(uint64_t a) { \
    using namespace fusion64; \
    if (MobileAudio::owns(a)) return unityCall(__func__,{a}); \
    if constexpr (scalarField(#key)) { \
        if (a && player.load()) { \
            auto value=readScalar(#key,a); \
            CHECK_SCALAR(key,value); \
            return value; \
        } \
    } \
    if constexpr (std::string_view(#key)=="class_from_type" || std::string_view(#key)=="type_get_class_or_element_class") { \
        if(a && player.load()) { \
            static thread_local MetadataCache cache; \
            const char *fn=__func__; \
            return cache.get(a,loadAt<uint64_t>(a),loadAt<uint32_t>(a,8),[&]{ return unityCall(fn,{a}); }); \
        } \
    } \
    return unityCall(__func__,{a}); \
}
#define FORWARD2(key) FUSION_API uint64_t il2cpp_##key(uint64_t a,uint64_t b) { \
    using namespace fusion64; \
    if constexpr (std::string_view(#key)=="field_has_attribute" || std::string_view(#key)=="class_has_attribute") { \
        if(a && b && player.load()) { \
            static thread_local MetadataCache cache; \
            const char *fn=__func__; \
            return cache.get(a,b,1,[&]{ return unityCall(fn,{a,b}); }); \
        } \
    } \
    if constexpr (std::string_view(#key)=="class_get_fields") { \
        if(a && b && player.load()) { \
            static thread_local MetadataCache cache; \
            auto old=loadAt<uint64_t>(b); \
            const char *fn=__func__; \
            auto next=cache.get(a,old,1,[&]{ return unityCall(fn,{a,b}); }); \
            if(next) *reinterpret_cast<uint64_t *>(b)=next; \
            return next; \
        } \
    } \
    return unityCall(__func__,{a,b}); \
}
#define FORWARD3(key) FUSION_API uint64_t il2cpp_##key(uint64_t a,uint64_t b,uint64_t c) { \
    if constexpr (std::string_view(#key)=="class_is_subclass_of") { \
        if(a && b && fusion64::player.load()) { \
            static thread_local fusion64::MetadataCache cache; \
            const char *fn=__func__; \
            return cache.get(a,b,uint8_t(c),[&]{ return fusion64::unityCall(fn,{a,b,c}); }); \
        } \
    } \
    return fusion64::unityCall(__func__,{a,b,c}); \
}
#define FORWARD4(key) FUSION_API uint64_t il2cpp_##key(uint64_t a,uint64_t b,uint64_t c,uint64_t d) { return fusion64::unityCall(__func__,{a,b,c,d}); }
#define FORWARD5(key) FUSION_API uint64_t il2cpp_##key(uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e) { return fusion64::unityCall(__func__,{a,b,c,d,e}); }
#include "exports.inl"
#undef FORWARD0
#undef FORWARD1
#undef FORWARD2
#undef FORWARD3
#undef FORWARD4
#undef FORWARD5
#undef FUSION_API
