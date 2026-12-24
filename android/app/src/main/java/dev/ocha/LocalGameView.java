package dev.ocha;

import android.content.Context;
import android.os.SystemClock;
import android.view.*;
import android.widget.TextView;
import io.flutter.plugin.common.*;
import io.flutter.plugin.platform.*;
import java.io.IOException;
import java.util.Map;

final class LocalGameView implements PlatformView {
    static final class Factory extends PlatformViewFactory {
        final BinaryMessenger messenger;
        Factory(BinaryMessenger messenger) {
            super(StandardMessageCodec.INSTANCE);
            this.messenger = messenger;
        }
        @Override public PlatformView create(Context context, int id, Object arguments) {
            return new LocalGameView(context, messenger, id, (Map<?, ?>) arguments);
        }
    }

    private final MethodChannel channel;
    private View view;
    private long downAt;
    private int modifiers;

    private LocalGameView(Context context, BinaryMessenger messenger, int id, Map<?, ?> args) {
        channel = new MethodChannel(messenger, "dev.ocha/local-web/" + id);
        final LocalGameBrowser browser;
        try {
            browser = new LocalGameBrowser(context, (String) args.get("game"), (String) args.get("entry"),
                error -> channel.invokeMethod("error", error));
        } catch (IOException | RuntimeException e) {
            TextView label = new TextView(context);
            label.setText("无法启动本地页面\n" + e.getMessage());
            view = label;
            return;
        }
        view = browser;
        browser.onFirstFrame = () -> channel.invokeMethod("ready", null);
        channel.setMethodCallHandler((call, result) -> {
            switch (call.method) {
                case "pause" -> {
                    if (Boolean.TRUE.equals(call.arguments)) browser.onPause();
                    else browser.onResume();
                }
                case "input" -> input((Map<?, ?>) call.arguments);
                default -> {
                    result.notImplemented();
                    return;
                }
            }
            result.success(null);
        });
        browser.start();
    }

    private void input(Map<?, ?> packet) {
        if (!(packet.get("phase") instanceof String phase) ||
            !(packet.get("kind") instanceof String kind)) return;
        switch (kind) {
            case "key" -> key(packet, phase);
            case "pointer" -> pointer(packet, phase);
        }
    }

    private void key(Map<?, ?> packet, String phase) {
        if (!(packet.get("code") instanceof String key) ||
            !(packet.get("device") instanceof Number device)) return;
        int source = switch (device.intValue()) {
            case 2 -> InputDevice.SOURCE_KEYBOARD;
            case 3 -> InputDevice.SOURCE_GAMEPAD;
            default -> 0;
        };
        int code = WebKeys.code(key);
        int action = WebKeys.action(phase);
        if (source == 0 || code == KeyEvent.KEYCODE_UNKNOWN || action < 0) return;
        modifiers = WebKeys.modifiers(modifiers, code, action);
        long now = SystemClock.uptimeMillis();
        view.dispatchKeyEvent(new KeyEvent(now, now, action, code,
            "repeat".equals(phase) ? 1 : 0, KeyEvent.normalizeMetaState(modifiers),
            KeyCharacterMap.VIRTUAL_KEYBOARD, 0, "cancel".equals(phase) ? KeyEvent.FLAG_CANCELED : 0,
            source));
    }

    private void pointer(Map<?, ?> packet, String phase) {
        if ("scroll".equals(phase)) {
            if (packet.get("scrollX") instanceof Number x && packet.get("scrollY") instanceof Number y)
                view.scrollBy(x.intValue(), y.intValue());
            return;
        }
        if (!(packet.get("x") instanceof Number x) || !(packet.get("y") instanceof Number y)) return;
        int action = switch (phase) {
            case "down" -> MotionEvent.ACTION_DOWN;
            case "move" -> MotionEvent.ACTION_MOVE;
            case "up" -> MotionEvent.ACTION_UP;
            case "cancel" -> MotionEvent.ACTION_CANCEL;
            default -> -1;
        };
        if (action < 0) return;
        long now = SystemClock.uptimeMillis();
        if (action == MotionEvent.ACTION_DOWN) downAt = now;
        if (downAt == 0) return;
        MotionEvent event = MotionEvent.obtain(downAt, now, action,
            x.floatValue() * view.getWidth(),
            y.floatValue() * view.getHeight(), 0);
        try { view.dispatchTouchEvent(event); }
        finally { event.recycle(); }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) downAt = 0;
    }

    @Override public View getView() { return view; }

    @Override public void dispose() {
        if (!(view instanceof LocalGameBrowser browser)) return;
        channel.setMethodCallHandler(null);
        view = null;
        browser.onFirstFrame = null;
        browser.stopLoading();
        browser.onPause();
        browser.destroy();
    }
}
