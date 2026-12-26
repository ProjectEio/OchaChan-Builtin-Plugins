#pragma once
#include "frame_buffer.hpp"
#include <cstdint>
#include <string_view>

namespace ocha {

// Compact binary TLV records for private host/Dart control calls (native byte order).
// Wire format: [tag: u8] [length: u32] [value: length bytes].
enum TlvTag : uint8_t {
    TlvText = 0x01,
    TlvFormats = 0x02,
    TlvBytes = 0x03,
    TlvConfigs = 0x04,
    TlvError = 0x7f,
};

inline void writeTlv(FrameBuffer &out, TlvTag tag, std::string_view value) {
    out.append(&tag, sizeof(tag));
    out.text(value);
}

} // namespace ocha
