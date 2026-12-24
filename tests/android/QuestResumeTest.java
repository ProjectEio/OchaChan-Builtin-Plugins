package dev.ocha;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Comparator;

/** Standalone JVM regression test. Uses only generated suspend file fixtures. */
public final class QuestResumeTest {
    private static final String[] NAMES = {"ランス・クエスト_920.ASD",
            "ランス・クエスト_920_INF.ASD", "ランス・クエスト_920_DAT.ASD"};

    private static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }

    private static void mustFail(Action operation) throws IOException {
        try {
            operation.run();
            throw new AssertionError("Expected an I/O error");
        } catch (IOException expected) {
            // A damaged backup or a live save must never be replaced.
        }
    }

    private interface Action { void run() throws IOException; }

    public static void main(String[] args) throws IOException {
        Path root = Files.createTempDirectory("ocha-quest-test");
        try {
            Path ini = root.resolve("AliceStart.ini");
            Path saves = Files.createDirectory(root.resolve("system4"));
            Files.writeString(ini, "; BootName = \"RanceQuest\"\r\nBootName = \"Other\"\r\n");
            check(QuestResume.open(ini.toString(), saves.toString()) == null);
            Files.writeString(ini, "BootName\t= \"RanceQuest\"\r\n");
            QuestResume q = QuestResume.open(ini.toString(), saves.toString());
            q.prepare();
            check(q.backups().length == 0);
            for (String name : NAMES) Files.writeString(saves.resolve(name), name);
            q.prepare();
            q.prepare();
            check(q.backups().length == 1);
            File copy = q.backups()[0];
            mustFail(() -> q.queue(copy));
            for (String name : NAMES) Files.delete(saves.resolve(name));
            q.queue(copy);
            Path data = saves.resolve(NAMES[2]);
            Files.writeString(data, "different");
            mustFail(q::prepare);
            check(Files.readString(data).equals("different") && !Files.exists(saves.resolve(NAMES[0])));
            Files.delete(data);
            q.prepare();
            for (String name : NAMES) check(Files.readString(saves.resolve(name)).equals(name));
            Files.writeString(data, "new");
            q.prepare();
            check(q.backups().length == 2);
            for (String name : NAMES) Files.delete(saves.resolve(name));
            Files.writeString(copy.toPath().resolve(NAMES[0]), "bad");
            mustFail(() -> q.queue(copy));
            check(!Files.exists(data));
            System.out.println("PASS QuestResume");
        } finally {
            try (var files = Files.walk(root)) {
                for (Path path : files.sorted(Comparator.reverseOrder()).toList()) Files.delete(path);
            }
        }
    }
}
