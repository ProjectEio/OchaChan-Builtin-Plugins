#pragma once
#include <ocha.h>

// Optional conventions used by the bundled players. Preserve existing binding
// IDs without reserving these actions in the public host interface.
enum {
    OCHA_ACT_SKIP = 3,
    OCHA_ACT_AUTO = 4,
    OCHA_ACT_LOG = 5,
    OCHA_ACT_SAVE = 6,
    OCHA_ACT_LOAD = 7,
    OCHA_ACT_QSAVE = 8,
    OCHA_ACT_QLOAD = 9,
    OCHA_ACT_CONFIG = 10,
    OCHA_ACT_HIDE_UI = 11,
    OCHA_ACT_UP = 12,
    OCHA_ACT_DOWN = 13,
    OCHA_ACT_LEFT = 14,
    OCHA_ACT_RIGHT = 15,
    OCHA_ACT_MENU = 16,
};

namespace ocha::runtime {
inline void navigationInputs(ocha_session h) {
    ocha_input(h, OCHA_ACT_CONFIRM, OCHA_DEV_KEY, "Enter", "确认");
    ocha_input(h, OCHA_ACT_CONFIRM, OCHA_DEV_KEY, "Space", "确认");
    ocha_input(h, OCHA_ACT_CONFIRM, OCHA_DEV_GAMEPAD, "GamepadA", "确认");
    ocha_input(h, OCHA_ACT_BACK, OCHA_DEV_KEY, "Escape", "返回");
    ocha_input(h, OCHA_ACT_BACK, OCHA_DEV_SYSTEM, "Back", "返回");
    ocha_input(h, OCHA_ACT_BACK, OCHA_DEV_GAMEPAD, "GamepadB", "返回");
    ocha_input(h, OCHA_ACT_QSAVE, OCHA_DEV_KEY, "F5", "快存");
    ocha_input(h, OCHA_ACT_QLOAD, OCHA_DEV_KEY, "F9", "快读");
    ocha_input(h, OCHA_ACT_UP, OCHA_DEV_KEY, "ArrowUp", "上");
    ocha_input(h, OCHA_ACT_DOWN, OCHA_DEV_KEY, "ArrowDown", "下");
    ocha_input(h, OCHA_ACT_LEFT, OCHA_DEV_KEY, "ArrowLeft", "左");
    ocha_input(h, OCHA_ACT_RIGHT, OCHA_DEV_KEY, "ArrowRight", "右");
}

inline void readerInputs(ocha_session h) {
    navigationInputs(h);
    ocha_input(h, OCHA_ACT_SKIP, OCHA_DEV_KEY, "ControlLeft", "快进");
    ocha_input(h, OCHA_ACT_SKIP, OCHA_DEV_KEY, "ControlRight", "快进");
    ocha_input(h, OCHA_ACT_AUTO, OCHA_DEV_KEY, "KeyA", "自动");
    ocha_input(h, OCHA_ACT_LOG, OCHA_DEV_KEY, "PageUp", "回看");
    ocha_input(h, OCHA_ACT_SAVE, OCHA_DEV_KEY, "KeyS", "保存");
    ocha_input(h, OCHA_ACT_LOAD, OCHA_DEV_KEY, "KeyL", "读取");
    ocha_input(h, OCHA_ACT_CONFIG, OCHA_DEV_KEY, "F10", "设置");
    ocha_input(h, OCHA_ACT_HIDE_UI, OCHA_DEV_KEY, "KeyH", "隐藏界面");
}
} // namespace ocha::runtime
