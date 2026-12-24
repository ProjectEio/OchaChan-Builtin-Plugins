// Desktop pixel checks only. Compiled separately from the redistributable plugins.
#define OCHA_TEST_PBUFFER
#include "../plugins/unity/src/plugin.cpp"

extern "C" __declspec(dllexport) const unsigned char *ocha_scene_rgba() {
    if (!UnityPlugin::captured) return nullptr;
    auto &gpu = UnityPlugin::captured->gpu;
    static unsigned char pixels[1280 * 720 * 4];
    if (gpu.surfaceW != 1280 || gpu.surfaceH != 720 || !gpu.makeCurrent()) return nullptr;
    glReadPixels(0, 0, 1280, 720, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    bool ok = glGetError() == GL_NO_ERROR;
    gpu.releaseCurrent();
    return ok ? pixels : nullptr;
}
