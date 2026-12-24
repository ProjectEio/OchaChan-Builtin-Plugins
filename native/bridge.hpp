#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#define OCHA_FFI extern "C" __declspec(dllexport)
#else
#define OCHA_FFI extern "C" __attribute__((visibility("default")))
#endif

// Private Flutter FFI. The plugin ABI lives in sdk/include/ocha/abi.h.
enum OchaDelivery : int { Opened, Update, Response, Closed };
enum OchaRequest : int { Post, Request, DrivenRequest };
constexpr int StartClock = 0; // Not a plugin event.

// A notification transfers ownership of data to the listener. Closed is final.
// The listener must not call back into the engine synchronously.
using OchaSink = void (*)(int64_t id, int delivery, int flags, unsigned events,
                          uint8_t *data, size_t length);

// Returns a binary TLV buffer (see native/tlv.hpp). The caller owns it and
// releases it with ocha_release. Writes the byte length to *out_len if non-null.
OCHA_FFI uint8_t *ocha_call(const char *op, const char *code, const char *root,
                            const char *active, size_t *out_len);
OCHA_FFI int64_t ocha_start(const char *code, const char *root, const char *active, OchaSink sink);
OCHA_FFI int ocha_submit(int64_t id, int type, int phase, int device, int action, int value,
                         unsigned revision, const char *code, float x, float y, int request);
OCHA_FFI void ocha_release(void *p);
