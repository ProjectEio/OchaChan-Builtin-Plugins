#pragma once
// Test-only decoder over the production binary FrameBuffer protocol.
// Keeps Engine free of a parallel JSON serialization path.
#include "engine.hpp"
#include "frame_buffer.hpp"
#include <cstdint>
#include <cstring>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace ocha::test {

inline std::string quoteJson(std::string_view s) {
    static constexpr char hex[] = "0123456789abcdef";
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c < 32) {
            out += "\\u00";
            out += hex[c >> 4];
            out += hex[c & 15];
        } else {
            if (c == '"' || c == '\\') out += '\\';
            out += static_cast<char>(c);
        }
    }
    return out + '"';
}

struct DecodedText {
    bool centered = false;
    float x = 0, y = 0, size = 0, maxW = 0;
    uint32_t argb = 0xffffffffu;
    std::string text;
};

struct DecodedFont {
    std::string file;
    uint64_t offset = 0;
    uint32_t length = 0;
};

struct DecodedBinding {
    int32_t action = 0, device = 0;
    std::string code, label;
};

struct DecodedControl {
    int32_t id = 0, kind = 0, value = 0, min = 0, max = 0, step = 0;
    std::string label;
    std::vector<std::string> options;
};

struct DecodedPanel {
    std::string plugin;
    uint32_t revision = 0;
    std::vector<DecodedBinding> bindings;
    std::vector<DecodedControl> items;
};

// Deltas are valid only until the next open, even if the host is reused.
class FrameSession {
    struct Reader {
        const uint8_t *data;
        size_t length, offset = 0;

        void need(size_t n) const {
            if (n > length - offset) throw std::runtime_error("truncated frame packet");
        }
        uint8_t byte() {
            need(1);
            return data[offset++];
        }
        uint32_t u32() {
            need(4);
            uint32_t v;
            std::memcpy(&v, data + offset, 4);
            offset += 4;
            return v;
        }
        int32_t i32() { return static_cast<int32_t>(u32()); }
        uint64_t u64() {
            need(8);
            uint64_t v;
            std::memcpy(&v, data + offset, 8);
            offset += 8;
            return v;
        }
        float f32() {
            need(4);
            float v;
            std::memcpy(&v, data + offset, 4);
            offset += 4;
            return v;
        }
        std::string text() {
            const uint32_t n = u32();
            need(n);
            std::string s(reinterpret_cast<const char *>(data + offset), n);
            offset += n;
            return s;
        }
    };

    FrameBuffer buffer_{};
    std::vector<DecodedText> texts_;
    DecodedFont font_{};
    DecodedPanel panel_{};
    bool prevAnimating_ = false;

  public:
    Engine &host;

    explicit FrameSession(Engine &engine) : host(engine) {}
    void open(const std::string &path) {
        host.open(path);
        texts_.clear();
        font_ = {};
        panel_ = {};
        prevAnimating_ = false;
    }

    std::string frame(float dt = 0.0f) {
        const int flags = host.framePacket(buffer_, dt);
        Reader r{buffer_.data, buffer_.length};

        if (flags & TextChanged) {
            const uint32_t count = r.u32();
            texts_.resize(count);
            for (auto &row : texts_) {
                const uint8_t mask = r.byte();
                if (mask & 1) row.centered = r.i32() != 0;
                if (mask & 2) row.x = r.f32();
                if (mask & 4) row.y = r.f32();
                if (mask & 8) row.size = r.f32();
                if (mask & 16) row.maxW = r.f32();
                if (mask & 32) row.argb = r.u32();
                if (mask & 64) row.text = r.text();
            }
        }

        if (flags & FontChanged) {
            font_.offset = r.u64();
            font_.length = r.u32();
            font_.file = r.text();
        }

        const bool emitPanel = (flags & (PanelChanged | PanelValues)) != 0;
        if (flags & PanelChanged) {
            panel_ = {};
            panel_.plugin = r.text();
            panel_.revision = r.u32();
            const uint32_t bCount = r.u32();
            panel_.bindings.reserve(bCount);
            for (uint32_t i = 0; i < bCount; ++i) {
                DecodedBinding b;
                b.action = r.i32();
                b.device = r.i32();
                b.code = r.text();
                b.label = r.text();
                panel_.bindings.push_back(std::move(b));
            }
            const uint32_t cCount = r.u32();
            panel_.items.reserve(cCount);
            for (uint32_t i = 0; i < cCount; ++i) {
                DecodedControl c;
                c.id = r.i32();
                c.kind = r.i32();
                c.label = r.text();
                c.value = r.i32();
                c.min = r.i32();
                c.max = r.i32();
                c.step = r.i32();
                const uint32_t oCount = r.u32();
                c.options.reserve(oCount);
                for (uint32_t j = 0; j < oCount; ++j) c.options.push_back(r.text());
                panel_.items.push_back(std::move(c));
            }
        } else if (flags & PanelValues) {
            if (panel_.plugin.empty()) throw std::runtime_error("PanelValues before PanelChanged");
            panel_.revision = r.u32();
            for (auto &c : panel_.items) c.value = r.i32();
        }

        struct Notice {
            std::string kind, value, engine;
        };
        std::vector<Notice> notices;
        if (flags & Notices) {
            const uint32_t count = r.u32();
            notices.reserve(count);
            for (uint32_t i = 0; i < count; ++i) {
                Notice n;
                n.kind = r.text();
                n.value = r.text();
                if (n.kind == "open_player") n.engine = r.text();
                notices.push_back(std::move(n));
            }
        }
        if (r.offset != r.length) throw std::runtime_error("trailing bytes in frame packet");

        const int timerMs = flags >> TimerShift;
        if (timerMs) notices.push_back({"timer", std::to_string(timerMs), {}});
        const bool animating = (flags & Animating) != 0;
        if (animating) notices.push_back({"animating", "1", {}});
        else if (prevAnimating_) notices.push_back({"animating", "0", {}});
        prevAnimating_ = animating;
        if (flags & Modal) notices.push_back({"modal", "1", {}});

        std::ostringstream ss;
        ss << "{\"width\":" << host.viewWidth()
           << ",\"height\":" << host.viewHeight() << ",\"font\":";
        if (font_.length) {
            ss << "{\"file\":" << quoteJson(font_.file) << ",\"offset\":" << font_.offset
               << ",\"length\":" << font_.length << "}";
        } else {
            ss << "null";
        }
        ss << ",\"texts\":[";
        for (size_t i = 0; i < texts_.size(); ++i) {
            if (i) ss << ',';
            const auto &t = texts_[i];
            ss << '[' << (t.centered ? 1 : 0) << ',' << t.x << ',' << t.y << ',' << t.size << ','
               << t.maxW << ',' << t.argb << ',' << quoteJson(t.text) << ']';
        }
        ss << "],\"notifications\":[";
        for (size_t i = 0; i < notices.size(); ++i) {
            if (i) ss << ',';
            const auto &n = notices[i];
            ss << '[' << quoteJson(n.kind) << ',' << quoteJson(n.value);
            if (n.kind == "open_player") ss << ',' << quoteJson(n.engine);
            ss << ']';
        }
        ss << ']';
        if (emitPanel) {
            ss << ",\"panel\":{\"plugin\":" << quoteJson(panel_.plugin)
               << ",\"revision\":" << panel_.revision << ",\"bindings\":[";
            for (size_t i = 0; i < panel_.bindings.size(); ++i) {
                if (i) ss << ',';
                const auto &b = panel_.bindings[i];
                ss << "{\"action\":" << b.action << ",\"device\":" << b.device
                   << ",\"code\":" << quoteJson(b.code) << ",\"label\":" << quoteJson(b.label)
                   << '}';
            }
            ss << "],\"items\":[";
            for (size_t i = 0; i < panel_.items.size(); ++i) {
                if (i) ss << ',';
                const auto &c = panel_.items[i];
                ss << "{\"id\":" << c.id << ",\"kind\":" << c.kind
                   << ",\"label\":" << quoteJson(c.label) << ",\"value\":" << c.value
                   << ",\"min\":" << c.min << ",\"max\":" << c.max << ",\"step\":" << c.step
                   << ",\"options\":[";
                for (size_t j = 0; j < c.options.size(); ++j) {
                    if (j) ss << ',';
                    ss << quoteJson(c.options[j]);
                }
                ss << "]}";
            }
            ss << "]}";
        }
        ss << '}';
        return ss.str();
    }
};

} // namespace ocha::test
