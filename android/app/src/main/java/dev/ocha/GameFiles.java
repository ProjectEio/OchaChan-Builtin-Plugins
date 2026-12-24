package dev.ocha;

import android.content.Context;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.util.regex.Pattern;

/** Resolve a launch once, before passing paths to a player or WebView. */
final class GameFiles {
    private static final Pattern ID = Pattern.compile("g-[0-9a-f-]{1,60}");
    final File data;
    final File entry;

    GameFiles(Context context, String id, String relative) throws IOException {
        if (id == null || !ID.matcher(id).matches()) throw new IOException("无效的游戏容器");
        File library = new File(context.getFilesDir(), "library").getCanonicalFile();
        data = directory(new File(library, id), "data");
        entry = below(data, relative);
    }

    private static File directory(File root, String name) throws IOException {
        File dir = new File(root, name);
        if (!dir.equals(dir.getCanonicalFile())) throw new IOException("无效的容器目录");
        return dir;
    }

    File saves(String engine) throws IOException {
        File dir = directory(data.getParentFile(), engine);
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("无法创建存档目录");
        return dir;
    }

    // Both the data directory and the page's parent are already canonical.
    static File below(File parent, String relative) throws IOException {
        if (relative == null || relative.contains("\\") || relative.contains(":") || relative.indexOf('\0') >= 0)
            throw new IOException("无效的游戏路径");
        for (String p : relative.split("/", -1)) {
            if (p.isEmpty() || p.equals(".") || p.equals("..")) throw new IOException("无效的游戏路径");
        }
        File child = new File(parent, relative).getCanonicalFile();
        if (!child.toPath().startsWith(parent.toPath()) || !child.isFile())
            throw new FileNotFoundException("未找到游戏资源");
        return child;
    }
}
