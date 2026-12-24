// Android ARM64 guest initialization regression. Use a private, hash-checked fixture.
#include "image64.hpp"
#include "machine64.hpp"
#include "win64.hpp"
#include "metadata.hpp"
#include "nativecall.hpp"
#include <fcntl.h>
#include <sys/stat.h>
#include <stdio.h>
using namespace fusion64;
static WinRuntime *app;
static volatile sig_atomic_t reported = 0;

// Simulate Unity installing its crash reporter between DllMain and its
// first IL2CPP call. The real x86 accessors must accept unaligned Windows
// data, including an access crossing a 16-byte boundary. The reporter must
// see unrelated signals and be restored when the player is detached.
static bool checkPlayerAlignment() {
    struct sigaction reporter{}, saved{}, restored{};
    reporter.sa_flags = SA_SIGINFO;
    sigemptyset(&reporter.sa_mask);
    reporter.sa_sigaction = [](int, siginfo_t *, void *) { reported = 1; };
    app->beforePlayerLoad();
    if (sigaction(SIGBUS, &reporter, &saved) || !app->afterPlayerLoad()) return false;
    if (raise(SIGBUS) || reported != 1) return false;
    reported = 0;
    alignas(16) uint8_t storage[64]{};
    for (unsigned offset : {0u, 13u, 15u, 1u, 0u}) {
        auto *data = storage + offset;
        const uint32_t length = 219 + offset;
        std::memcpy(data + 16, &length, sizeof(length));
        uintptr_t actual = 0;
        if (!app->invoke("il2cpp_string_length", {uintptr_t(data)}, actual) ||
            uint32_t(actual) != length || reported) return false;
    }
    app->beforePlayerLoad();
    if (sigaction(SIGBUS, &saved, &restored) || !(restored.sa_flags & SA_SIGINFO) ||
        restored.sa_sigaction != reporter.sa_sigaction) return false;
    return app->afterPlayerLoad();
}

// Regress Directory.GetFiles, which the game calls to select an existing profile.
// Only inspect the known metadata fixture. This deliberately creates no saves.
static bool checkDirectory() {
    int fd = open("il2cpp_data/Metadata", O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    DirectoryScan scan, missing;
    constexpr char16_t filter[] = u"GLOBAL-*.d?t";
    constexpr char16_t expected[] = u"global-metadata.dat";
    constexpr size_t length = sizeof(expected) - 2;
    struct UnicodeString {
        uint16_t bytes, capacity;
        uint32_t pad;
        const char16_t *data;
    } pattern{sizeof(filter) - 2, sizeof(filter), 0, filter};
    alignas(8) uint8_t buffer[128]{};
    uint64_t status[2]{};
    HostCall a{};
    a.args[4] = uintptr_t(status);
    a.args[5] = uintptr_t(buffer);
    a.args[6] = 68;
    a.args[7] = 2;
    a.args[8] = 1;
    a.args[9] = uintptr_t(&pattern);
    auto query = [&](DirectoryScan &s, uint32_t code, size_t n) {
        return DirectoryScan::query(&s, fd, a) == code && status[0] == code && status[1] == n;
    };
    bool ok = query(scan, 0x80000005, 0); // keep the pending entry on buffer overflow
    a.args[6] = sizeof(buffer);
    a.args[9] = 0;
    ok = ok && query(scan, 0, 68 + length)
        && loadAt<uint32_t>(uintptr_t(buffer), 0) == 0
        && loadAt<uint64_t>(uintptr_t(buffer), 40) == 14444160
        && loadAt<uint32_t>(uintptr_t(buffer), 60) == length
        && !memcmp(buffer + 68, expected, length)
        && query(scan, 0x80000006, 0);
    a.args[7] = 1;
    a.args[8] = 0;
    a.args[10] = 1;
    ok = ok && query(scan, 0, 64 + length) && !memcmp(buffer + 64, expected, length);
    a.args[9] = uintptr_t(&pattern);
    pattern.data = u"absent-*.d?t";
    ok = ok && query(missing, 0xc000000f, 0);
    close(fd);
    return ok;
}

// Dots in a dump of a nested class correspond to a slash in a Unity
// internal-call name. Check the original method flags and parameter types
// instead of inferring register positions from managed overloads.
template<class Invoke>
static bool checkFloatBindings(Invoke call, uintptr_t domain) {
    size_t n = 0;
    auto list = reinterpret_cast<const uintptr_t *>(
        call("il2cpp_domain_get_assemblies", {domain, uintptr_t(&n)}));
    if (!list || !n) return false;
    size_t checked = 0, floats = 0, mismatches = 0;
    bool particles = false;
    for (size_t i = 0; i < n; ++i) {
        auto image = call("il2cpp_assembly_get_image", {list[i]});
        if (!image) return false;
        auto name = reinterpret_cast<const char *>(call("il2cpp_image_get_name", {image}));
        if (!name || !std::string_view(name).starts_with("UnityEngine.")) continue;
        auto count = call("il2cpp_image_get_class_count", {image});
        for (size_t j = 0; j < count; ++j) {
            auto cls = call("il2cpp_image_get_class", {image, j});
            if (!cls) return false;
            uintptr_t it = 0;
            while (auto method = call("il2cpp_class_get_methods", {cls, uintptr_t(&it)})) {
                uint32_t impl = 0;
                auto flags = call("il2cpp_method_get_flags", {method, uintptr_t(&impl)});
                if (!(impl & 0x1000)) continue;  // MethodImplAttributes.InternalCall
                std::string key;
                for (auto c = cls; c; c = call("il2cpp_class_get_declaring_type", {c})) {
                    if (!key.empty()) key.insert(0, "/");
                    key.insert(0, reinterpret_cast<const char *>(call("il2cpp_class_get_name", {c})));
                    auto ns = reinterpret_cast<const char *>(call("il2cpp_class_get_namespace", {c}));
                    if (ns && *ns) key.insert(0, std::string(ns) + ".");
                }
                key += "::";
                key += reinterpret_cast<const char *>(call("il2cpp_method_get_name", {method}));
                auto argc = call("il2cpp_method_get_param_count", {method});
                unsigned start = flags & 0x10 ? 0 : 1; // instance has a leading this pointer
                if (argc + start > 24) return false;
                uint32_t mask = 0;
                for (unsigned p = 0; p < argc; ++p) {
                    auto type = call("il2cpp_method_get_param", {method, p});
                    if (!type) return false;
                    auto scalar = call("il2cpp_type_get_type", {type});
                    if ((scalar == 12 || scalar == 13) && !uint8_t(call("il2cpp_type_is_byref", {type})))
                        mask |= 1u << (p + start); // IL2CPP_TYPE_R4, IL2CPP_TYPE_R8
                }
                ++checked;
                if (mask) ++floats;
                if (key == "UnityEngine.ParticleSystem/MainModule::set_simulationSpeed_Injected")
                    particles = mask == 2;
                if (fpSlots(key) != mask) {
                    if (mismatches++ < 20)
                        fprintf(stderr, "Wrong float slots %s: %#x expected %#x\n",
                                key.c_str(), fpSlots(key), mask);
                }
            }
        }
    }
    printf("Unity bindings %zu, with floating-point arguments %zu, mismatches %zu\n",
           checked, floats, mismatches);
    return checked && floats && particles && !mismatches;
}

static uint64_t receiveSpeed(uintptr_t module, float speed) {
    return module == 0x12345 ? std::bit_cast<uint32_t>(speed) : UINT64_MAX;
}

static bool checkParticleCall() {
    constexpr auto key = "UnityEngine.ParticleSystem/MainModule::set_simulationSpeed_Injected";
    for (float speed : {0.0f, 0.5f, 1.0f, 2.0f}) {
        HostCall guest{};
        guest.args[0] = 0x12345;
        guest.args[1] = 0xDEADBEEF;
        guest.fp[1] = std::bit_cast<uint32_t>(speed);
        NativeCall native;
        native.function = uintptr_t(&receiveSpeed);
        native.prepare(guest, fpSlots(key));
        invokeNative(&native);
        if (native.result != guest.fp[1]) return false;
    }
    return true;
}

int main(int argc, char **argv) {
    if (argc != 2 || chdir(argv[1])) return 2;
    setbuf(stderr,nullptr);
    setbuf(stdout,nullptr);
    if (!checkDirectory()) {
        fprintf(stderr, "Directory enumeration regression\n");
        return 20;
    }
    puts("PASS directory scan, wildcard, overflow, restart and missing file");
    int fd = open("GameAssembly.dll",O_RDONLY|O_CLOEXEC);
    struct stat st{};
    if (fd<0 || fstat(fd,&st) || st.st_size!=62642176) return 3;
    auto *bytes = static_cast<uint8_t *>(mmap(nullptr,st.st_size,PROT_READ,MAP_PRIVATE,fd,0));
    close(fd);
    if (bytes==MAP_FAILED) return 4;
    app = new WinRuntime;
    bool ready=app->open({bytes,static_cast<size_t>(st.st_size)},argv[1]);
    munmap(bytes,st.st_size);
    if (!ready) return 5;
    if(!app->boot()) return 6;
    if (!checkPlayerAlignment()) return 24;
    puts("PASS Windows unaligned reads, player signal dispatch and restoration");
    auto call=[](const char *name, Args a={}) -> uintptr_t {
        uintptr_t ret=0;
        if(!app->invoke(name,a,ret)) {
            fprintf(stderr,"FAILED %s\n",name);
            _exit(7);
        }
        return ret;
    };
    auto path=std::string(argv[1])+"/il2cpp_data";
    call("il2cpp_set_data_dir",{uintptr_t(path.c_str())});
    const char *args[]={"PlantsVsZombiesRH.exe",nullptr};
    call("il2cpp_set_commandline_arguments",{1,uintptr_t(args)});
    if(!call("il2cpp_init",{uintptr_t("IL2CPP Root Domain")})) return 8;
    auto domain=call("il2cpp_domain_get");
    size_t count=0;
    if(!domain || !call("il2cpp_domain_get_assemblies",{domain,uintptr_t(&count)}) || count!=75)
        return 9;
    printf("assemblies=%zu\n",count);
    // Unity's native audio and loading threads call thread_attach and then
    // exit without an explicit detach. An exited OS thread must disappear
    // from the guest list before shutdown waits on it.
    auto threadCount = [&]() {
        size_t n = 0;
        if (!call("il2cpp_thread_get_all_attached_threads", {uintptr_t(&n)})) return size_t(0);
        return n;
    };
    const auto initial = threadCount();
    if (!initial) return 21;
    for (int i = 0; i < 3; ++i) {
        bool attached = false;
        std::thread worker([&] {
            if (!app->enter()) return;
            auto thread = call("il2cpp_thread_attach", {domain});
            attached = thread && call("il2cpp_thread_current") == thread &&
                       threadCount() == initial + 1;
            if (i == 1 && thread) call("il2cpp_thread_detach", {thread});
        });
        worker.join();
        const auto after = threadCount();
        if (!attached || after != initial) {
            fprintf(stderr, "Thread exit %d: attached=%d, count %zu -> %zu\n",
                    i, attached, initial, after);
            return 22;
        }
    }
    printf("PASS Android thread exit and explicit detach, %zu threads remain\n", initial);
    // A native Unity stack may be the only place a live managed reference
    // exists until its next managed call. A weak handle lets the test
    // observe a lost reference without reading the contents of a freed object.
    {
        constexpr unsigned roots = 96;
        volatile uintptr_t live[roots]{};
        uint32_t weak[roots]{};
        for (unsigned i = 0; i < roots; ++i) {
            const auto name = "native-root-" + std::to_string(i);
            live[i] = call("il2cpp_string_new", {uintptr_t(name.c_str())});
            weak[i] = call("il2cpp_gchandle_new_weakref", {live[i], 0});
            if (!weak[i] || !live[i]) return 23;
        }
        for (int i = 0; i < 3; ++i) call("il2cpp_gc_collect", {2});
        size_t alive = 0;
        for (unsigned i = 0; i < roots; ++i) {
            if (call("il2cpp_gchandle_get_target", {weak[i]}) == live[i]) ++alive;
            live[i] = 0;
        }
        printf("Native stack roots %zu/%u\n", alive, roots);
        if (alive != roots) return 24;
        for (int i = 0; i < 3; ++i) call("il2cpp_gc_collect", {2});
        size_t released = 0;
        for (auto handle : weak) {
            if (!call("il2cpp_gchandle_get_target", {handle})) ++released;
            call("il2cpp_gchandle_free", {handle});
        }
        // A conservative scan can keep an object in a saved register.
        printf("Dropped native roots reclaimed %zu/%u\n", released, roots);
        if (released < roots - 4) return 25;
    }
    size_t fields=0,methods=0,verified=0;
    auto compare=[&](uintptr_t object,std::initializer_list<const char *> keys) {
        for(auto key:keys) {
            if(!scalarField(key)) return false;
            auto symbol=std::string("il2cpp_")+key;
            auto expected=call(symbol.c_str(),{object});
            if(symbol.find("_is_")!=symbol.npos) expected=uint8_t(expected);
            auto actual=readScalar(key,object);
            if(expected!=actual) {
                fprintf(stderr,"Incorrect %s result %lx expected %lx\n",key,actual,expected);
                return false;
            }
            ++verified;
        }
        return true;
    };
    for(auto row: {std::pair{"Assembly-CSharp",4860u}, {"mscorlib",1742u},{"UnityEngine.CoreModule",857u}}) {
        auto asmPtr=call("il2cpp_domain_assembly_open",{domain,uintptr_t(row.first)});
        if(!asmPtr) return 10;
        auto im=call("il2cpp_assembly_get_image",{asmPtr});
        if(!im) return 11;
        auto n=call("il2cpp_image_get_class_count",{im});
        auto name=reinterpret_cast<const char *>(call("il2cpp_image_get_name",{im}));
        if(!name || n!=row.second || std::string(row.first)+".dll"!=name) return 12;
        printf("%s %zu\n",name,n);
        for(size_t i=0;i<n;i+=47) {
            auto cls=call("il2cpp_image_get_class",{im,i});
            if(!cls || !compare(cls,{"class_get_name","class_get_namespace","class_get_parent",
                "class_get_type","class_get_element_class","class_is_valuetype","class_is_enum",
                "class_get_flags","class_get_rank","class_get_image","class_get_declaring_type",
                "class_num_fields","class_is_generic","class_is_inflated"})) return 13;
            auto type=call("il2cpp_class_get_type",{cls});
            if(!type || !compare(type,{"type_get_attrs","type_get_type","type_is_byref"})) return 14;
            uintptr_t iter=0;
            while(auto field=call("il2cpp_class_get_fields",{cls,uintptr_t(&iter)})) {
                if(!compare(field,{"field_get_name","field_get_type","field_get_offset",
                                   "field_get_parent","field_get_flags"})) return 15;
                ++fields;
            }
            iter=0;
            while(auto method=call("il2cpp_class_get_methods",{cls,uintptr_t(&iter)})) {
                if(!compare(method,{"method_get_name","method_get_class","method_is_generic",
                                    "method_is_inflated","method_is_instance"})) return 16;
                if(loadAt<uint8_t>(method,0x52)!=call("il2cpp_method_get_param_count",{method})) return 17;
                ++methods;
            }
        }
    }
    auto str=call("il2cpp_string_new",{uintptr_t("Fusion 4.2")});
    if(!str || !compare(str,{"object_get_class"}) ||
       call("il2cpp_string_length",{str})!=loadAt<uint32_t>(str,16)) return 18;
    if(!methods || !fields || verified<1000) return 19;
    printf("PASS %zu metadata comparisons, %zu fields, %zu methods\n",verified,fields,methods);
    if (!checkFloatBindings(call, domain)) return 26;
    if (!checkParticleCall()) return 27;
    puts("PASS Unity float bindings and Win64 to ARM64 particle speed");
    call("il2cpp_shutdown");
    printf("PASS Android FEX guest shutdown\n");
    delete app;
    return 0;
}
