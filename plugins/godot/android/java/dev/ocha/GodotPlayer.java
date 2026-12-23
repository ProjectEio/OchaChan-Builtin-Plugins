package dev.ocha;

import android.content.Context;
import android.content.Intent;
import android.os.ResultReceiver;
import java.io.File;
import java.io.IOException;
import java.util.Locale;

final class GodotPlayer {
    static void registerPlayers(PlayerRegistry registry) {
        registry.register("godot", (context, game, engine, entry, frame) ->
                launch(context, game, entry, frame));
    }

    static Intent launch(Context context, String id, String entry, ResultReceiver frame) throws IOException {
        GameFiles files = new GameFiles(context, id, entry);
        File pack = files.entry;
        if (!pack.getName().toLowerCase(Locale.ROOT).endsWith(".pck"))
            throw new IOException("无法打开独立的 Godot 游戏包");
        File save = files.saves("godot");
        return new Intent().setClassName(context, "dev.ocha.GodotGameActivity")
                .putExtra("command_line_params", new String[]{"--main-pack", pack.getPath()})
                .putExtra("frame", frame).putExtra("save", save.getPath());
    }
}
