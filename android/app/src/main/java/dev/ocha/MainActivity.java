package dev.ocha;

import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ResultReceiver;
import android.view.Surface;
import android.view.WindowManager;
import io.flutter.embedding.android.FlutterActivity;
import io.flutter.embedding.engine.FlutterEngine;
import io.flutter.plugin.common.MethodCall;
import io.flutter.plugin.common.MethodChannel;
import io.flutter.view.TextureRegistry;
import java.io.IOException;
import java.util.HashMap;
import java.util.Map;

/** Hosts the external texture and the optional offline document surface. */
public final class MainActivity extends FlutterActivity {
    static { System.loadLibrary("ocha"); }

    private static native void nativeSetSurface(long sessionId, Surface surface, int width, int height);

    private static final int PLAYER_REQUEST = 0x5344;
    private final PlayerRegistry players = new PlayerRegistry();
    private MethodChannel.Result running;
    private final Map<Long, TextureRegistry.SurfaceProducer> producers = new HashMap<>();

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        WindowManager.LayoutParams lp = getWindow().getAttributes();
        lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(lp);
    }

    @Override
    public void configureFlutterEngine(FlutterEngine engine) {
        super.configureFlutterEngine(engine);
        var messenger = engine.getDartExecutor().getBinaryMessenger();
        engine.getPlatformViewsController().getRegistry().registerViewFactory(
            "dev.ocha/local-web", new LocalGameView.Factory(messenger));
        var player = new MethodChannel(messenger, "dev.ocha/player");
        player.setMethodCallHandler((call, result) -> startPlayer(player, call, result));
        new MethodChannel(messenger, "dev.ocha/update")
            .setMethodCallHandler(new AppUpdate(this));
        new MethodChannel(messenger, "dev.ocha/surface")
            .setMethodCallHandler(this::handleSurface);
    }

    private void startPlayer(MethodChannel player, MethodCall call, MethodChannel.Result result) {
        if (!"run".equals(call.method)) {
            result.notImplemented();
            return;
        }
        if (running != null) {
            result.error("busy", "已有游戏在运行", null);
            return;
        }
        try {
            ResultReceiver receiver = new ResultReceiver(new Handler(Looper.getMainLooper())) {
                @Override protected void onReceiveResult(int code, Bundle data) {
                    if (running == result) player.invokeMethod("firstFrame", null);
                }
            };
            Intent intent = players.launch(this, call.argument("game"), call.argument("engine"),
                call.argument("entry"), receiver);
            running = result;
            startActivityForResult(intent, PLAYER_REQUEST);
        } catch (IOException | RuntimeException e) {
            running = null;
            result.error("player", e.getMessage(), null);
        }
    }

    @Override protected void onActivityResult(int request, int code, Intent data) {
        if (request != PLAYER_REQUEST) {
            super.onActivityResult(request, code, data);
            return;
        }
        MethodChannel.Result callback = running;
        running = null;
        if (callback == null) return;
        if (code == RESULT_OK) {
            callback.success(null);
            return;
        }
        String detail = data == null ? null : data.getStringExtra("error");
        callback.error("player", detail == null ? "游戏中断，请检查资源和容器日志" : detail, null);
    }

    private void handleSurface(MethodCall call, MethodChannel.Result result) {
        if (!(call.argument("session") instanceof Number id) || id.longValue() <= 0) {
            result.error("args", "无效的游戏会话", null);
            return;
        }
        switch (call.method) {
            case "attach" -> attach(id.longValue(), call, result);
            case "detach" -> {
                detach(id.longValue());
                result.success(null);
            }
            default -> result.notImplemented();
        }
    }

    private void attach(long sessionId, MethodCall call, MethodChannel.Result result) {
        if (!(call.argument("width") instanceof Number width) || width.intValue() <= 0 ||
            !(call.argument("height") instanceof Number height) || height.intValue() <= 0) {
            result.error("args", "无效的画面尺寸", null);
            return;
        }
        detach(sessionId);
        var producer = getFlutterEngine().getRenderer().createSurfaceProducer();
        producer.setSize(width.intValue(), height.intValue());
        producer.setCallback(new TextureRegistry.SurfaceProducer.Callback() {
            @Override public void onSurfaceAvailable() {
                publishSurface(sessionId, producer);
            }
            @Override public void onSurfaceCleanup() {
                nativeSetSurface(sessionId, null, 0, 0);
            }
        });
        producers.put(sessionId, producer);
        publishSurface(sessionId, producer);
        result.success(producer.id());
    }

    private static void publishSurface(long sessionId, TextureRegistry.SurfaceProducer producer) {
        Surface surface = producer.getSurface();
        if (surface != null && surface.isValid())
            nativeSetSurface(sessionId, surface, producer.getWidth(), producer.getHeight());
    }

    private void detach(long sessionId) {
        var producer = producers.remove(sessionId);
        if (producer == null) return;
        nativeSetSurface(sessionId, null, 0, 0);
        producer.release();
    }

    @Override
    protected void onDestroy() {
        for (Long id : producers.keySet().toArray(new Long[0]))
            detach(id);
        super.onDestroy();
    }
}
