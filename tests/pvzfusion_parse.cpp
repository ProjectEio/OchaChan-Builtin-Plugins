#include "player.hpp"
#include <array>
#include <cassert>
#include <string>

int main(int argc, char **argv) {
    assert(argc == 3);
    using Fields = std::array<std::string, OCHA_FIELD_COUNT>;
    Fields values{};
    OchaHost host{};
    host.abi = OCHA_ABI;
    host.size = sizeof(host);
    host.data_dir = argv[1];
    host.context = &values;
    host.get_field = [](void *p, OchaField key) {
        return static_cast<Fields *>(p)->at(key).c_str();
    };
    host.set_field = [](void *p, OchaField key, const char *value) {
        static_cast<Fields *>(p)->at(key) = value;
        return 0;
    };
    ocha::pvzfusion::Player plugin;
    for (auto *entry : {"../PlantsVsZombiesRH.exe", "PlantsVsZombies.exe", "UnityPlayer.dll"}) {
        values[OCHA_FIELD_ENTRY] = entry;
        assert(plugin.onParse(&host) == OCHA_DECLINED);
    }
    values[OCHA_FIELD_ENTRY] = "missing/PlantsVsZombiesRH.exe";
    assert(plugin.onParse(&host) == OCHA_INDEX_ONLY && values[OCHA_FIELD_VERSION].empty());
    values[OCHA_FIELD_ENTRY] = "PlantsVsZombiesRH.exe";
    assert(plugin.onParse(&host) == OCHA_INDEX_ONLY);
    assert(values[OCHA_FIELD_VERSION] == "4.2");
    assert(values[OCHA_FIELD_FORMAT].find("IL2CPP v31") != std::string::npos);
    assert(!values[OCHA_FIELD_REASON].empty());
    host.lib_path = [](void *, const char *name) -> const char * {
        return (!std::strcmp(name, "libmain.so") || !std::strcmp(name, "libunity.so") ||
                !std::strcmp(name, "libil2cpp.so")) ? name : nullptr;
    };
    assert(plugin.onParse(&host) == OCHA_INDEX_ONLY);
    assert(values[OCHA_FIELD_REASON].find("pvzfusion.zip") != std::string::npos);
    host.plugin_dir = argv[2];
    values[OCHA_FIELD_REASON].clear();
    assert(plugin.onParse(&host) == 0);
    assert(values[OCHA_FIELD_RUNTIME] == "Unity Android + FEX x64");
    assert(values[OCHA_FIELD_ENTRY] == "PlantsVsZombiesRH.exe");
    assert(values[OCHA_FIELD_METADATA] == values[OCHA_FIELD_ENTRY]);
    assert(values[OCHA_FIELD_REASON].empty());
    bool requested = false;
    struct Launch {
        Fields fields;
        bool *requested;
    } launch{values, &requested};
    host.context = &launch;
    host.get_field = [](void *p, OchaField key) {
        return static_cast<Launch *>(p)->fields.at(key).c_str();
    };
    host.notify = [](void *p, OchaNotice notice, const char *value) {
        auto *state = static_cast<Launch *>(p);
        assert(notice == OCHA_NOTICE_OPEN_PLAYER);
        assert(state->fields[OCHA_FIELD_ENTRY] == value);
        *state->requested = true;
    };
    assert(!requested);
    assert(plugin.onStart(&host, {}) == 0 && requested);
    std::puts("PASS package, version, path, missing runtime or conversion, explicit Android launch");
}
