#pragma once
#include "dimensions.hpp"

namespace ocha::majiro {
// Script settings are scoped to the game instance. In particular reg_* accesses
// only the game's own value table, including on a Windows test host.
struct Settings {
    string fontName, cacheFace;
    int textSpeed = 0, autoSpeed = -1;
    int mode = 0;
    bool modeChanged = false, ultra = false, fastAllowed = true;
    bool mouse = true, fullscreen = false, joy = true, previousSelection = true;
    bool console = false, clearHistory = false;
    int historyDepth = 0, invalidateDepth = 0;
    int pressed = 0, held = 0, debounce = 0, remaining = 0;
    unordered_map<string, Value> values;

    void select(int m, bool ultraFast = false) {
        mode = m;
        ultra = ultraFast;
        modeChanged = true;
    }
    void button(int mask, bool down) {
        if (down) {
            held |= mask;
            pressed |= mask;
        } else
            held &= ~mask;
    }
    int consume() {
        int value = exchange(pressed, 0);
        if (remaining > 0) {
            --remaining;
            value &= ~debounce;
        }
        return value;
    }
    bool run(u32 id, const vector<Value> &a, Value &out, bool &failed) {
        auto n = a.size();
        auto number = [&](int alt = 0) { return n ? a[0].i : alt; };
        auto bad = [&]() { return failed = true; };
        switch (id) {
        case 0x098399f2: // set_font_cache
            if (n != 3 || a[0].s.size() > 1024 || a[1].i <= 0 || a[2].i <= 0 || a[1].i > 1024 ||
                a[2].i > 1024)
                return bad();
            cacheFace = a[0].s;
            break;
        case 0x1ec3c6bb:
            if ((n != 1 && n != 2) || a[0].s.size() > 1024)
                return bad();
            fontName = a[0].s;
            break;
        case 0xc5270429:
            if (n)
                return bad();
            out = fontName.empty() ? cacheFace : fontName;
            break;
        case 0x80177286:   // reg_read
        case 0xa2e45c9c:   // reg_read$
        case 0x9a1aceca:   // reg_write
        case 0xedb64309: { // reg_write_string
            if ((n != 1 && n != 2) || a[0].s.empty() || a[0].s.size() > 1024)
                return bad();
            auto name = lower(a[0].s);
            auto it = values.find(name);
            if (id == 0x80177286 || id == 0xa2e45c9c) {
                if (it != values.end())
                    out = it->second;
                else if (n == 2)
                    out = a[1];
            } else {
                if (n != 2 || (it == values.end() && values.size() >= 1024) || a[1].s.size() > 4096)
                    return bad();
                values[std::move(name)] = a[1];
            }
            break;
        }
        case 0x62374297: // screen_mode
            if (n > 1)
                return bad();
            if (n)
                fullscreen = number() != 0;
            out = int(fullscreen);
            break;
        case 0x6501cc30: // set_mojispeed
        case 0x6ed38886: // set_autospeed
            if (n != 1) return bad();
            (id == 0x6501cc30 ? textSpeed : autoSpeed) = number();
            break;
        case 0x0ebc053b: // auto_mode_config
        case 0x3eabf498: // fast_mode_config
            if (n != 1) return bad();
            break;
        case 0xca30043a: // set_joy
        case 0xf9d94e91: // joy_set_enable
            if (n != 1) return bad();
            joy = number() != 0;
            break;
        case 0xb7e3e81c:
            if (n > 1)
                return bad();
            debounce = number(1);
            remaining = 3;
            break;
        default:
            // All remaining settings have an empty parameter list.
            switch (id) {
            case 0xee154520:
                out = autoSpeed;
                break;
            case 0xe5c70196:
                out = textSpeed;
                break;
            case 0xc21f8b49:
                out = int(mode == 1);
                break; // is_auto_mode
            case 0xa62aa5eb:
                out = int(mode == 2 && fastAllowed);
                break;
            case 0x38721a26:
                out = int(ultra);
                break;
            case 0x818a4b92:
                select(0);
                break;
            case 0xf3d276f1:
                if (ultra)
                    select(0);
                break;
            case 0xe5bf6530:
                if (mode == 1)
                    select(0);
                break;
            case 0xfac4f361:
                select(1);
                break;
            case 0x9ef1ddc3:
            case 0x4b306c5c:
                select(2);
                break;
            case 0xc102bcc3:
                select(2, true);
                break;
            case 0x81ce0485:
                fastAllowed = false;
                break;
            case 0x8c7f4c1e:
                fastAllowed = true;
                break;
            case 0x86e933d1:
                out = int(exchange(previousSelection, false));
                break;
            case 0xc68c011a:
                previousSelection = true;
                break;
            case 0x60085fa4:
                out = exchange(mouse, false) ? -1 : 0;
                break;
            case 0x44bc7555:
                mouse = true;
                break;
            case 0xb1681699:
                out = int(joy);
                break;
            case 0x892e9b20:
                out = consume();
                break;
            case 0x2075c300:
                out = held;
                break;
            case 0x5b87a41d:
                out = int(console);
                break;
            case 0xd4066e31: // histbuff_disable
            case 0x4133d7a9: // histbuff_enable
                if (historyDepth > 4096 || historyDepth < -4096)
                    return bad();
                historyDepth += id == 0xd4066e31 ? 1 : -1;
                break;
            case 0xe6a97e70:
                clearHistory = true;
                break;
            case 0xcf2b1e50:
                if (invalidateDepth >= 4096)
                    return bad();
                ++invalidateDepth;
                break;
            case 0x6de6cdfc:
                if (!invalidateDepth)
                    return bad();
                --invalidateDepth;
                break;
            default:
                return false;
            }
            if (n)
                return bad();
        }
        return true;
    }
};
} // namespace ocha::majiro
