#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{"pvzfusion", "植物大战僵尸融合版 4.2", {
    ocha_create_detector("PlantsVsZombiesRH.exe", "Unity IL2CPP", ocha_signature("MZ"),
                         ocha_companion("PlantsVsZombiesRH_Data/data.unity3d"), ocha_preview()),
}};

OCHA_MODULE("pvzfusion", OCHA_ENGINE, ocha_register_player<ocha::pvzfusion::Player>)
