package dev.ocha;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;

/** Run on the host JVM against the Android build's classes and android.jar. */
public final class PlayerRegistryTest {
    private static void checkGameFiles() throws IOException {
        Path data = Files.createTempDirectory("ocha-data-").toRealPath();
        Path entry = data.resolve("index.html");
        try {
            Files.createFile(entry);
            if (!GameFiles.below(data.toFile(), "index.html").toPath().equals(entry))
                throw new AssertionError("Wrong entry");
            for (String path : new String[]{"../index.html", "./index.html", "/index.html",
                    "data//index.html", "folder/../index.html", "C:/index.html", "missing"}) {
                try {
                    GameFiles.below(data.toFile(), path);
                    throw new AssertionError("Accepted invalid entry " + path);
                } catch (IOException expected) {
                    // Invalid paths must fail before they reach a player.
                }
            }
        } finally {
            Files.deleteIfExists(entry);
            Files.delete(data);
        }
    }

    public static void main(String[] args) throws IOException {
        checkGameFiles();
        PlayerRegistry registry = new PlayerRegistry();
        String unknown;
        try {
            registry.launch(null, null, "unregistered", null, null);
            throw new AssertionError("Unknown engine accepted");
        } catch (IOException expected) {
            unknown = expected.getMessage();
        }
        for (String id : new String[]{"system3", "system4", "reallive", "godot"}) {
            try {
                // An invalid container must be rejected by the registered adapter,
                // before it accesses a Context or creates an Android Intent.
                registry.launch(null, "../bad", id, "entry", null);
                throw new AssertionError("Accepted invalid container for " + id);
            } catch (IOException expected) {
                if (unknown.equals(expected.getMessage())) throw new AssertionError("Missing " + id);
            }
        }
        boolean[] called = {false};
        PlayerRegistry.Launcher test = (context, game, engine, entry, frame) -> {
            called[0] = "test_player".equals(engine) && "folder/start".equals(entry);
            return null;
        };
        registry.register("test_player", test);
        registry.launch(null, "g-0", "test_player", "folder/start", null);
        if (!called[0]) throw new AssertionError("Player hand-off failed");
        try {
            registry.register("test_player", test);
            throw new AssertionError("Duplicate engine accepted");
        } catch (IllegalArgumentException expected) {
            System.out.println("PASS Android player registration and dispatch");
        }
    }
}
