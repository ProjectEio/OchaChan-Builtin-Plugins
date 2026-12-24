// A real Android EGL window backed by an ImageReader. Needs no UI or game assets.
#include "ocha.h"
#include <media/NdkImageReader.h>
#include <android/hardware_buffer.h>
#include <dlfcn.h>
#include <cassert>
#include <cstdio>
#include <unistd.h>

static bool animating;
static bool rawExe;
int main() {
    setbuf(stdout, nullptr);
    auto lib = dlopen("./pvz.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
        puts(dlerror());
        return 1;
    }
    auto init = reinterpret_cast<OchaModuleInit>(dlsym(lib, "ocha_module_register"));
    OchaModuleEnv env{OCHA_ABI, sizeof(env), nullptr,
                      [](void *, const OchaDetector *d) { return d && d->path ? 0 : -1; }};
    OchaPlugin api{};
    assert(init && !init(&env, &api) && !strcmp(api.id, "pvz"));
    OchaHost h{OCHA_ABI, sizeof(h)};
    h.data_dir = ".";
    h.save_dir = ".";
    h.list_files = [](void *, const char *query) {
        if (!rawExe)
            return !strcmp(query, "pvz.fex") ? "pvz.fex" : "";
        if (!strcmp(query, ".exe"))
            return "PlantsVsZombies.exe";
        return !strcmp(query, "main.pak") ? "main.pak" : "";
    };
    h.get_field = [](void *, OchaField) { return rawExe ? "PlantsVsZombies.exe" : "pvz.fex"; };
    h.set_field = [](void *, OchaField, const char *) { return 0; };
    h.notify = [](void *, OchaNotice n, const char *v) {
        if (n == OCHA_NOTICE_ANIMATING)
            animating = *v == '1';
    };
    h.view_width = 1280;
    h.view_height = 720;
    AImageReader *reader = nullptr;
    assert(AImageReader_newWithUsage(1280, 720, AIMAGE_FORMAT_RGBA_8888,
                                     AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN |
                                         AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT,
                                     4, &reader) == AMEDIA_OK);
    ANativeWindow *window = nullptr;
    assert(AImageReader_getWindow(reader, &window) == AMEDIA_OK);
    h.window = window;
    auto event = [&](int type) {
        OchaEvent e{type};
        e.x = 640;
        e.y = 360;
        e.dt = 1.0f / 60;
        e.window = window;
        assert(api.events[type] && !api.events[type](&h, &e));
    };
    for (int i = 0; i < 2; ++i) {
        rawExe = i == 1;
        h.instance = api.create(&h);
        assert(h.instance && api.parse(&h) == OCHA_READY);
        puts(rawExe ? "start PE32" : "start OCHA386");
        event(OCHA_START);
        assert(animating);
        for (int frame = 0; frame < 3; ++frame) {
            // The third frame unlocks a texture, the present fence and the
            // readback target before yielding at the primary Blt.
            if (frame == 2) {
                event(OCHA_FRAME);
                event(OCHA_FRAME);
                event(OCHA_FRAME);
            }
            event(OCHA_FRAME);
            AImage *image = nullptr;
            for (int retry = 0; retry < 100 && !image; retry++) {
                AImageReader_acquireLatestImage(reader, &image);
                if (!image)
                    usleep(10000);
            }
            assert(image);
            int stride = 0, length = 0;
            uint8_t *data = nullptr;
            assert(AImage_getPlaneRowStride(image, 0, &stride) == AMEDIA_OK);
            assert(AImage_getPlaneData(image, 0, &data, &length) == AMEDIA_OK);
            assert(length > 360 * stride + 640 * 4 + 3);
            auto *center = data + 360 * stride + 640 * 4;
            printf("RGBA %u %u %u %u\n", center[0], center[1], center[2], center[3]);
            if (!frame)
                assert(center[0] == 0x66 && center[1] == 0x88 && center[2] == 0x22 && center[3] == 0xff);
            else if (frame == 1) {
                assert(center[0] == 0xce && center[1] == 0x39 && center[2] == 0x34 && center[3] == 0xff);
                auto *left = data + 360 * stride + 200 * 4;
                assert(left[0] == 0x33 && left[1] == 0x22 && left[2] == 0x11 && left[3] == 0xff);
            } else {
                assert(center[0] == 0xcc && center[1] == 0x77 && center[2] == 0x22 && center[3] == 0xff);
                auto *right = data + 360 * stride + 880 * 4;
                assert(right[0] == 0x40 && right[1] == 0x80 && right[2] == 0xc0 && right[3] == 0xff);
            }
            AImage_delete(image);
        }
        event(OCHA_PAUSE);
        assert(!animating);
        event(OCHA_RESUME);
        // Drain initial window activation messages before waiting for input.
        for (int j = 0; j < 8 && animating; ++j)
            event(OCHA_FRAME);
        assert(!animating);
        OchaEvent key{OCHA_INPUT};
        key.phase = OCHA_PHASE_DOWN;
        key.device = OCHA_DEV_KEY;
        key.code = "KeyA";
        assert(api.events[OCHA_INPUT] && !api.events[OCHA_INPUT](&h, &key));
        key.phase = OCHA_PHASE_UP;
        assert(!api.events[OCHA_INPUT](&h, &key));
        event(OCHA_DOWN);
        assert(animating);
        event(OCHA_TOUCH);
        for (int j = 0; j < 16 && animating; j++)
            event(OCHA_FRAME);
        assert(!animating);
        event(OCHA_STOP);
        api.destroy(h.instance);
    }
    AImageReader_delete(reader);
    dlclose(lib);
    puts("PASS FEX direct");
}
