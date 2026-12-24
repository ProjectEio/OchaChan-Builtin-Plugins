#pragma once
#ifdef __ANDROID__
#include <cassert>
#include <media/NdkImageReader.h>
#include <unistd.h>

struct Output {
    AImageReader *reader = nullptr;
    ANativeWindow *window = nullptr;
    Output() {
        assert(AImageReader_new(640, 360, AIMAGE_FORMAT_RGBA_8888, 3, &reader) == AMEDIA_OK);
        assert(AImageReader_getWindow(reader, &window) == AMEDIA_OK);
    }
    ~Output() { AImageReader_delete(reader); }
    template <typename Read> unsigned sample(Read read) {
        AImage *im = nullptr;
        for (int i = 0; i < 100 && !im; ++i) {
            AImageReader_acquireLatestImage(reader, &im);
            if (!im)
                usleep(5000);
        }
        assert(im);
        uint8_t *p = nullptr;
        int n = 0;
        assert(AImage_getPlaneData(im, 0, &p, &n) == AMEDIA_OK && n >= 4);
        int stride = 0;
        assert(AImage_getPlaneRowStride(im, 0, &stride) == AMEDIA_OK);
        assert(stride >= 640 * 4 && n >= 359 * stride + 640 * 4);
        auto result = read(p, stride);
        AImage_delete(im);
        return result;
    }
    unsigned pixel(int x = 0, int y = 0) {
        assert(x >= 0 && x < 640 && y >= 0 && y < 360);
        return sample([&](const uint8_t *p, int stride) {
            p += y * stride + x * 4;
            return p[0] | (p[1] << 8) | (p[2] << 16);
        });
    }
};
#endif
