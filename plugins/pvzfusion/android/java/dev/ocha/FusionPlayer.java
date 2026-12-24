package dev.ocha;

import android.content.Intent;
import java.io.IOException;

/** This registrar never initializes Unity or opens the game's library. */
final class FusionPlayer {
    static void registerPlayers(PlayerRegistry registry) {
        registry.register("pvzfusion", (context, game, engine, entry, frame) -> {
            GameFiles files = new GameFiles(context, game, entry);
            if (!files.entry.getName().equals("PlantsVsZombiesRH.exe"))
                throw new IOException("请选择融合版 4.2 原版游戏目录");
            return new Intent().setClassName(context, "dev.ocha.FusionActivity")
                    .putExtra("game", game).putExtra("entry", entry).putExtra("frame", frame);
        });
    }
}
