package com.unity3d.player;

import android.content.Context;
import io.flutter.embedding.engine.FlutterEngine;
import io.flutter.plugin.common.MethodChannel;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.util.HashMap;

/** Local instrumentation for the signed 2022.3.62f1c1 Android support module. */
public final class FusionUnityProbe {
    public static void register(Context context, FlutterEngine engine) {
        new MethodChannel(engine.getDartExecutor().getBinaryMessenger(), "dev.ocha/pvzfusion-test")
            .setMethodCallHandler((call, result) -> {
                if (!call.method.equals("load")) {
                    result.notImplemented();
                    return;
                }
                try {
                    String name = call.argument("test");
                    if (name == null || !name.matches("pvzfusion-test-[A-Za-z0-9_-]+"))
                        throw new IOException("Invalid test directory");
                    File root = new File(context.getFilesDir(), name).getCanonicalFile();
                    if (!root.getParentFile().equals(context.getFilesDir().getCanonicalFile()))
                        throw new IOException("Unexpected test path");
                    File nativeDir = new File(context.getApplicationInfo().nativeLibraryDir);
                    File dir = new File(root, "native");
                    if (!dir.mkdir()) throw new IOException("Expected a fresh test");
                    File bridge = new File(dir, "libil2cpp.so");
                    Files.copy(new File(nativeDir, "libunity.so").toPath(), new File(dir, "libunity.so").toPath());
                    Files.copy(new File(root, "code/plugins/pvzfusion/pvzfusion.so").toPath(), bridge.toPath());
                    System.load(new File(nativeDir, "libmain.so").getPath());
                    HashMap<String, Object> state = new HashMap<>();
                    state.put("nativeLoader", NativeLoader.load(dir.getPath()));
                    result.success(state);
                } catch (LinkageError | RuntimeException | IOException error) {
                    result.error("unity-load", error.toString(), null);
                }
            });
    }
}
