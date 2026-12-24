package dev.ocha;

import android.content.Context;
import android.content.Intent;
import android.os.ResultReceiver;
import java.io.IOException;
import java.util.HashMap;
import java.util.Map;

/** Only adapters compiled into the application can create a player Intent. */
final class PlayerRegistry {
    interface Launcher {
        Intent launch(Context context, String game, String engine, String entry,
                      ResultReceiver frame) throws IOException;
    }

    private final Map<String, Launcher> launchers = new HashMap<>();

    PlayerRegistry() {
        BundledPlayers.register(this);
    }

    void register(String engine, Launcher launcher) {
        if (launchers.putIfAbsent(engine, launcher) != null)
            throw new IllegalArgumentException("重复注册播放器 " + engine);
    }

    Intent launch(Context context, String game, String engine, String entry,
                  ResultReceiver frame) throws IOException {
        Launcher launcher = launchers.get(engine);
        if (launcher == null) throw new IOException("当前应用没有对应的播放器");
        return launcher.launch(context, game, engine, entry, frame);
    }
}
