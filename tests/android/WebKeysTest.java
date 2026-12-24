package dev.ocha;

import static android.view.KeyEvent.*;

public final class WebKeysTest {
    public static void main(String[] args) {
        assert WebKeys.action("cancel") == ACTION_UP;
        assert WebKeys.action("up") == ACTION_UP;
        assert WebKeys.action("repeat") == ACTION_DOWN;
        assert WebKeys.action("move") == -1;
        assert WebKeys.code("GamepadA") == KEYCODE_BUTTON_A;
        assert WebKeys.code("GamepadB") == KEYCODE_BUTTON_B;
        assert WebKeys.code("GamepadR3") == KEYCODE_BUTTON_THUMBR;
        assert WebKeys.code("KeyZ") == KEYCODE_Z;
        assert WebKeys.code("Digit9") == KEYCODE_9;
        assert WebKeys.code("Numpad0") == KEYCODE_NUMPAD_0;
        assert WebKeys.code("F12") == KEYCODE_F12;
        assert WebKeys.code("Escape") == KEYCODE_ESCAPE;
        assert WebKeys.code("ControlRight") == KEYCODE_CTRL_RIGHT;
        for (String bad : new String[] {"", "Esc", "Ctrl", "Keya", "KeyA0", "DigitA", "F0", "F13", "HID:1"})
            assert WebKeys.code(bad) == KEYCODE_UNKNOWN;
        int held = WebKeys.modifiers(0, KEYCODE_CTRL_LEFT, ACTION_DOWN);
        held = WebKeys.modifiers(held, KEYCODE_CTRL_RIGHT, ACTION_DOWN);
        held = WebKeys.modifiers(held, KEYCODE_CTRL_LEFT, WebKeys.action("cancel"));
        assert WebKeys.modifiers(held, KEYCODE_S, ACTION_DOWN) == META_CTRL_RIGHT_ON;
        assert WebKeys.modifiers(held, KEYCODE_CTRL_RIGHT, ACTION_UP) == 0;
        System.out.println("PASS WebView physical keys, gamepad, modifiers and cancellation");
    }
}
