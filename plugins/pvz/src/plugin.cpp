#include "formats.hpp"
#ifdef __ANDROID__
#include "../fex/player.hpp"
#endif
#include "player.hpp"

constexpr ModuleSpec spec{"pvz", "植物大战僵尸 / 屑版", {
    ocha_create_detector("pvz.fex", "FEX x86", ocha_signature("OCHA386"), ocha_preview()),
    ocha_create_detector("main.pak", "PopCap PAK", ocha_signature(pvz::pakHeader), ocha_preview()),
    ocha_create_detector("properties/LawnStrings.txt", "PvZ resources",
                         ocha_companion("properties/resources.xml"), ocha_min_size(1), ocha_preview()),
    ocha_create_detector("PlantsVsZombies.exe", "PvZ PC", ocha_signature("MZ"), ocha_preview()),
    ocha_create_detector("植物大战僵尸.exe", "PvZ PC", ocha_signature("MZ"), ocha_preview()),
    ocha_create_detector("植物大战僵尸屑版.exe", "PvZ PC", ocha_signature("MZ"), ocha_preview()),
}};

#ifdef __ANDROID__
struct Player final : pvzfex::Player {
    int onParse(ocha_session h) {
        int result = pvzfex::Player::onParse(h);
        return result == OCHA_DECLINED ? pvz::Detection{}.onParse(h) : result;
    }
};
#else
using Player = pvz::Detection;
#endif
OCHA_MODULE("pvz", OCHA_ENGINE, ocha_register_player<Player>)
