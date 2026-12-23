package dev.ocha;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Arrays;
import java.util.Comparator;
import java.util.regex.Pattern;

/** Rance Quest rebuilds TapirEngine scenes only through its own suspend files.
 * The game consumes slot 920 on resume. Keep immutable copies outside the VM. */
final class QuestResume {
    private static final Pattern KEY = Pattern.compile("[0-9a-f]{64}");
    private static final Pattern BOOT = Pattern.compile(
            "(?im)^[\\t ]*BootName[\\t ]*=[\\t ]*\"RanceQuest\"");
    private static final String BASE = "ランス・クエスト_920";
    private static final String[] FILES = {BASE + "_DAT.ASD", BASE + "_INF.ASD", BASE + ".ASD"};
    private final Path saves, history;

    static QuestResume open(String entry, String saves) throws IOException {
        File ini = new File(entry);
        if (!ini.getName().equalsIgnoreCase("AliceStart.ini") || ini.length() > 1048576)
            return null;
        String text = new String(Files.readAllBytes(ini.toPath()), StandardCharsets.ISO_8859_1);
        if (!BOOT.matcher(text).find()) return null;
        return new QuestResume(new File(saves).toPath());
    }

    private QuestResume(Path saves) throws IOException {
        this.saves = saves;
        history = saves.resolveSibling("quest-resume");
        if (!Files.exists(history, LinkOption.NOFOLLOW_LINKS)) Files.createDirectory(history);
        if (!Files.isDirectory(history, LinkOption.NOFOLLOW_LINKS))
            throw new IOException("中断备份目录不可用");
    }

    private static boolean complete(Path dir) throws IOException {
        if (!Files.isDirectory(dir, LinkOption.NOFOLLOW_LINKS)) return false;
        for (String name : FILES) {
            Path file = dir.resolve(name);
            if (!Files.isRegularFile(file, LinkOption.NOFOLLOW_LINKS) || Files.size(file) == 0)
                return false;
        }
        return true;
    }

    private static String digest(Path dir) throws IOException {
        try {
            MessageDigest md = MessageDigest.getInstance("SHA-256");
            byte[] buf = new byte[16384];
            for (String name : FILES) {
                Path file = dir.resolve(name);
                md.update(Long.toString(Files.size(file)).getBytes(StandardCharsets.US_ASCII));
                md.update((byte) 0);
                try (InputStream in = Files.newInputStream(file)) {
                    int n;
                    while ((n = in.read(buf)) > 0) md.update(buf, 0, n);
                }
            }
            StringBuilder out = new StringBuilder();
            for (byte b : md.digest()) out.append(Integer.toHexString((b & 255) + 256), 1, 3);
            return out.toString();
        } catch (NoSuchAlgorithmException impossible) {
            throw new AssertionError(impossible);
        }
    }

    private static void copy(Path src, Path dst) throws IOException {
        for (String name : FILES) Files.copy(src.resolve(name), dst.resolve(name));
    }

    // Only run before SDL enters the game. No active save writes at this point.
    void prepare() throws IOException {
        Path request = history.resolve("restore");
        if (complete(saves)) {
            String key = digest(saves);
            Path dst = history.resolve(key);
            if (!Files.exists(dst, LinkOption.NOFOLLOW_LINKS)) {
                Path tmp = Files.createTempDirectory(history, ".pending-");
                try {
                    copy(saves, tmp);
                    if (!digest(tmp).equals(key)) throw new IOException("中断档备份校验失败");
                    Files.move(tmp, dst, StandardCopyOption.ATOMIC_MOVE);
                } finally {
                    discardStage(tmp);
                }
            } else if (!complete(dst) || !digest(dst).equals(key)) {
                throw new IOException("中断档备份损坏，请保留原档");
            }
            if (Files.deleteIfExists(request)) throw new IOException("保留当前中断档，未替换");
            return;
        }
        if (!Files.isRegularFile(request, LinkOption.NOFOLLOW_LINKS)) return;
        String key = new String(Files.readAllBytes(request), StandardCharsets.US_ASCII);
        if (!KEY.matcher(key).matches()) throw new IOException("无效的中断档编号");
        Path src = history.resolve(key);
        if (!complete(src) || !digest(src).equals(key)) throw new IOException("中断备份校验失败");
        Path tmp = Files.createTempDirectory(history, ".restore-");
        try {
            copy(src, tmp);
            if (!digest(tmp).equals(key)) throw new IOException("中断档恢复校验失败");
            // Never replace a different file, even if the original set is incomplete.
            for (String name : FILES) {
                Path dest = saves.resolve(name);
                if (Files.exists(dest, LinkOption.NOFOLLOW_LINKS)
                        && (!Files.isRegularFile(dest, LinkOption.NOFOLLOW_LINKS)
                        || !Arrays.equals(Files.readAllBytes(dest), Files.readAllBytes(tmp.resolve(name)))))
                    throw new IOException("存在不同的残留中断档，已保留原文件");
            }
            for (String name : FILES) {
                Path dest = saves.resolve(name);
                if (!Files.exists(dest, LinkOption.NOFOLLOW_LINKS))
                    Files.move(tmp.resolve(name), dest);
            }
            Files.delete(request);
        } finally {
            discardStage(tmp);
        }
    }

    private static void discardStage(Path tmp) throws IOException {
        if (!Files.isDirectory(tmp, LinkOption.NOFOLLOW_LINKS)) return;
        for (String name : FILES) Files.deleteIfExists(tmp.resolve(name));
        Files.delete(tmp);
    }

    File[] backups() {
        File[] dirs = history.toFile().listFiles(f -> KEY.matcher(f.getName()).matches()
                && Files.isDirectory(f.toPath(), LinkOption.NOFOLLOW_LINKS));
        if (dirs == null) return new File[0];
        Arrays.sort(dirs, Comparator.comparingLong(File::lastModified).reversed());
        return dirs;
    }

    void queue(File dir) throws IOException {
        if (complete(saves)) throw new IOException("已有中断档，请先在标题画面选择「中断游戏再开」");
        String key = dir.getName();
        if (!KEY.matcher(key).matches() || !history.resolve(key).equals(dir.toPath())
                || !complete(dir.toPath()) || !digest(dir.toPath()).equals(key))
            throw new IOException("中断备份校验失败");
        Path tmp = Files.createTempFile(history, ".request-", ".tmp");
        try {
            Files.write(tmp, key.getBytes(StandardCharsets.US_ASCII));
            Files.move(tmp, history.resolve("restore"), StandardCopyOption.ATOMIC_MOVE);
        } finally {
            Files.deleteIfExists(tmp);
        }
    }
}
