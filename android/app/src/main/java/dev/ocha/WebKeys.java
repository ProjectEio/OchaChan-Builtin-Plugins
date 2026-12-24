package dev.ocha;

import static android.view.KeyEvent.*;
import static java.util.Map.entry;

import java.util.Map;

/** Translate the same physical codes used by Flutter and the native plugins. */
final class WebKeys {
    private WebKeys() {}

    static int action(String phase) {
        return switch (phase) {
            case "down", "repeat" -> ACTION_DOWN;
            case "up", "cancel" -> ACTION_UP;
            default -> -1;
        };
    }

    static int modifiers(int held, int code, int action) {
        int bit = switch (code) {
            case KEYCODE_CTRL_LEFT -> META_CTRL_LEFT_ON;
            case KEYCODE_CTRL_RIGHT -> META_CTRL_RIGHT_ON;
            case KEYCODE_SHIFT_LEFT -> META_SHIFT_LEFT_ON;
            case KEYCODE_SHIFT_RIGHT -> META_SHIFT_RIGHT_ON;
            case KEYCODE_META_LEFT -> META_META_LEFT_ON;
            case KEYCODE_META_RIGHT -> META_META_RIGHT_ON;
            case KEYCODE_ALT_LEFT -> META_ALT_LEFT_ON;
            case KEYCODE_ALT_RIGHT -> META_ALT_RIGHT_ON;
            default -> 0;
        };
        return action == ACTION_DOWN ? held | bit : held & ~bit;
    }

    private static final Map<String, Integer> NAMED = Map.ofEntries(
        entry("F1", KEYCODE_F1), entry("F2", KEYCODE_F2),
        entry("F3", KEYCODE_F3), entry("F4", KEYCODE_F4),
        entry("F5", KEYCODE_F5), entry("F6", KEYCODE_F6),
        entry("F7", KEYCODE_F7), entry("F8", KEYCODE_F8),
        entry("F9", KEYCODE_F9), entry("F10", KEYCODE_F10),
        entry("F11", KEYCODE_F11), entry("F12", KEYCODE_F12),
        entry("Enter", KEYCODE_ENTER),
        entry("Escape", KEYCODE_ESCAPE),
        entry("Backspace", KEYCODE_DEL),
        entry("Tab", KEYCODE_TAB),
        entry("Space", KEYCODE_SPACE),
        entry("Minus", KEYCODE_MINUS),
        entry("Equal", KEYCODE_EQUALS),
        entry("BracketLeft", KEYCODE_LEFT_BRACKET),
        entry("BracketRight", KEYCODE_RIGHT_BRACKET),
        entry("Backslash", KEYCODE_BACKSLASH),
        entry("Semicolon", KEYCODE_SEMICOLON),
        entry("Quote", KEYCODE_APOSTROPHE),
        entry("Backquote", KEYCODE_GRAVE),
        entry("Comma", KEYCODE_COMMA),
        entry("Period", KEYCODE_PERIOD),
        entry("Slash", KEYCODE_SLASH),
        entry("CapsLock", KEYCODE_CAPS_LOCK),
        entry("PrintScreen", KEYCODE_SYSRQ),
        entry("ScrollLock", KEYCODE_SCROLL_LOCK),
        entry("Pause", KEYCODE_BREAK),
        entry("Insert", KEYCODE_INSERT),
        entry("Home", KEYCODE_MOVE_HOME),
        entry("PageUp", KEYCODE_PAGE_UP),
        entry("Delete", KEYCODE_FORWARD_DEL),
        entry("End", KEYCODE_MOVE_END),
        entry("PageDown", KEYCODE_PAGE_DOWN),
        entry("ArrowLeft", KEYCODE_DPAD_LEFT),
        entry("ArrowRight", KEYCODE_DPAD_RIGHT),
        entry("ArrowUp", KEYCODE_DPAD_UP),
        entry("ArrowDown", KEYCODE_DPAD_DOWN),
        entry("NumLock", KEYCODE_NUM_LOCK),
        entry("NumpadDivide", KEYCODE_NUMPAD_DIVIDE),
        entry("NumpadMultiply", KEYCODE_NUMPAD_MULTIPLY),
        entry("NumpadSubtract", KEYCODE_NUMPAD_SUBTRACT),
        entry("NumpadAdd", KEYCODE_NUMPAD_ADD),
        entry("NumpadEnter", KEYCODE_NUMPAD_ENTER),
        entry("NumpadDecimal", KEYCODE_NUMPAD_DOT),
        entry("ControlLeft", KEYCODE_CTRL_LEFT),
        entry("ControlRight", KEYCODE_CTRL_RIGHT),
        entry("AltLeft", KEYCODE_ALT_LEFT),
        entry("AltRight", KEYCODE_ALT_RIGHT),
        entry("ShiftLeft", KEYCODE_SHIFT_LEFT),
        entry("ShiftRight", KEYCODE_SHIFT_RIGHT),
        entry("MetaLeft", KEYCODE_META_LEFT),
        entry("MetaRight", KEYCODE_META_RIGHT),
        entry("GamepadA", KEYCODE_BUTTON_A),
        entry("GamepadB", KEYCODE_BUTTON_B),
        entry("GamepadC", KEYCODE_BUTTON_C),
        entry("GamepadX", KEYCODE_BUTTON_X),
        entry("GamepadY", KEYCODE_BUTTON_Y),
        entry("GamepadZ", KEYCODE_BUTTON_Z),
        entry("GamepadL1", KEYCODE_BUTTON_L1),
        entry("GamepadL2", KEYCODE_BUTTON_L2),
        entry("GamepadL3", KEYCODE_BUTTON_THUMBL),
        entry("GamepadR1", KEYCODE_BUTTON_R1),
        entry("GamepadR2", KEYCODE_BUTTON_R2),
        entry("GamepadR3", KEYCODE_BUTTON_THUMBR),
        entry("GamepadStart", KEYCODE_BUTTON_START),
        entry("GamepadSelect", KEYCODE_BUTTON_SELECT),
        entry("GamepadMode", KEYCODE_BUTTON_MODE)
    );

    static int code(String key) {
        if (key.isEmpty()) return KEYCODE_UNKNOWN;
        char last = key.charAt(key.length() - 1);
        if (key.length() == 4 && key.startsWith("Key") && last >= 'A' && last <= 'Z')
            return KEYCODE_A + last - 'A';
        if (last >= '0' && last <= '9') {
            if (key.length() == 6 && key.startsWith("Digit")) return KEYCODE_0 + last - '0';
            if (key.length() == 7 && key.startsWith("Numpad")) return KEYCODE_NUMPAD_0 + last - '0';
        }
        return NAMED.getOrDefault(key, KEYCODE_UNKNOWN);
    }
}
