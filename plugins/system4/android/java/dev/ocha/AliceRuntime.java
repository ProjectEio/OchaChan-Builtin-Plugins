package dev.ocha;

import java.io.File;
import java.io.IOException;
import java.util.Locale;

/** Select the shipped interpreter from a validated game entry, never a library path from a plugin. */
enum AliceRuntime {
    SYSTEM3("system3", "System 1–3"),
    SYSTEM35("xsystem35", "System 3.x"),
    SYSTEM4("xsystem4", "System 4");

    final String library, title;

    AliceRuntime(String library, String title) {
        this.library = library;
        this.title = title;
    }

    static AliceRuntime select(String engine, File boot) throws IOException {
        String name = boot.getName().toLowerCase(Locale.ROOT);
        if ("system3".equals(engine)) {
            if (name.equals("adisk.dat")) return SYSTEM3;
            if (name.equals("adisk.ald") || name.endsWith("sa.ald") || name.endsWith("sa_chs.ald"))
                return SYSTEM35;
        }
        if ("system4".equals(engine) && (name.equals("alicestart.ini") || name.endsWith(".ain")))
            return SYSTEM4;
        throw new IOException("启动文件与 AliceSoft 引擎不匹配");
    }

    String[] arguments(File boot, String saves) {
        if (this == SYSTEM4)
            return new String[]{"--save-folder", saves, "--save-format=rsm", "--encoding", "auto",
                    boot.getPath()};
        File root = boot.getParentFile();
        if (this == SYSTEM35) {
            File[] flags = root.listFiles(f -> f.isFile() && (f.getName().equalsIgnoreCase("System39.ini")
                    || f.getName().equalsIgnoreCase("System39.ain")));
            if (flags != null && flags.length != 0)
                return new String[]{"-gamedir", root.getPath(), "-savedir", saves, "-saveformat", "system39"};
        }
        return new String[]{"-gamedir", root.getPath(), "-savedir", saves};
    }
}
