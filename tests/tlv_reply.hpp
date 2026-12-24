#pragma once
#include "tlv.hpp"
#include <cassert>
#include <cstring>
#include <string>
#include <utility>

namespace ocha {
inline std::pair<TlvTag, std::string> readReply(const uint8_t *data, size_t length) {
    constexpr size_t header = sizeof(TlvTag) + sizeof(uint32_t);
    assert(data && length >= header);
    uint32_t size;
    std::memcpy(&size, data + sizeof(TlvTag), sizeof(size));
    assert(size == length - header);
    return {static_cast<TlvTag>(*data), {reinterpret_cast<const char *>(data + header), size}};
}
} // namespace ocha
