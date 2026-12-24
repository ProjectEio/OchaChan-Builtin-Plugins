package dev.ocha;

import android.content.res.AssetManager;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.DataInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.DigestOutputStream;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Arrays;
import java.util.List;
import java.util.function.IntConsumer;
import java.util.zip.InflaterInputStream;

/** Reconstruct Unity's private, uncompressed Android expansion in one sequential pass. */
final class FusionArchive {
    static final List<String> MANAGED = List.of(
            "il2cpp_data/Metadata/global-metadata.dat", "il2cpp_data/Resources/0Harmony.dll-resources.dat",
            "il2cpp_data/Resources/mscorlib.dll-resources.dat", "il2cpp_data/Resources/Newtonsoft.Json.dll-resources.dat",
            "il2cpp_data/Resources/System.Data.dll-resources.dat", "il2cpp_data/Resources/System.Drawing.dll-resources.dat");
    private static final int BLOCK = 131072;
    private static final int BUFFER = 262144;
    private static final int MAX_SIZE = 1300 * 1024 * 1024;
    private static final byte[] MAGIC = "OCHA4F01".getBytes(StandardCharsets.US_ASCII);

    static void require(boolean valid) throws IOException {
        if (!valid) throw new IOException("融合版 4.2 资源或转换数据不匹配");
    }

    private static final class Blocks {
        private final DataInputStream source;
        private final int[] packed, plain;
        private final byte[] modes;
        private final byte[] input = new byte[BLOCK];
        private final byte[] data = new byte[BLOCK];
        private int block, pos, limit;

        Blocks(DataInputStream instructions, FileInputStream game) throws IOException {
            int start = instructions.readInt();
            int count = instructions.readInt();
            require(start == 31712 && count == 8757);
            packed = new int[count];
            plain = new int[count];
            modes = new byte[count];
            long total = start;
            for (int i = 0; i < count; ++i) {
                packed[i] = instructions.readInt();
                plain[i] = instructions.readInt();
                modes[i] = instructions.readByte();
                require(packed[i] > 0 && packed[i] <= BLOCK && plain[i] > 0 && plain[i] <= BLOCK);
                require(modes[i] == 0 ? packed[i] == plain[i] : modes[i] == 2 || modes[i] == 3);
                total += packed[i];
            }
            require(total == 456324097L && total == game.getChannel().size());
            game.getChannel().position(start);
            source = new DataInputStream(new BufferedInputStream(game, BUFFER));
        }

        void next() throws IOException {
            require(block < packed.length);
            pos = 0;
            limit = plain[block];
            if (modes[block] == 0) {
                source.readFully(data, 0, limit);
            } else {
                source.readFully(input, 0, packed[block]);
                decode(input, packed[block], data, limit);
            }
            ++block;
        }

        void consume(int amount, OutputStream dest, byte[] mask) throws IOException {
            int at = 0;
            while (amount > 0) {
                if (pos == limit) next();
                int n = Math.min(limit - pos, amount);
                if (mask != null) {
                    for (int i = 0; i < n; ++i) data[pos + i] ^= mask[at + i];
                }
                if (dest != null) dest.write(data, pos, n);
                amount -= n;
                at += n;
                pos += n;
            }
        }

        boolean complete() { return block == packed.length && pos == limit; }
    }

    // Raw UnityFS LZ4 and LZ4HC blocks share the same token format. No
    // native decoder or external storage permission is required.
    static void decode(byte[] src, int size, byte[] dst, int expected) throws IOException {
        require(size >= 0 && size <= src.length && expected >= 0 && expected <= dst.length);
        int ip = 0, op = 0;
        while (ip < size) {
            int token = src[ip++] & 255;
            int len = token >>> 4;
            if (len == 15) {
                int n;
                do {
                    require(ip < size);
                    n = src[ip++] & 255;
                    len += n;
                } while (n == 255);
            }
            require(len <= size - ip && len <= expected - op);
            System.arraycopy(src, ip, dst, op, len);
            op += len;
            ip += len;
            if (ip == size) break;
            require(ip + 2 <= size);
            int distance = (src[ip] & 255) | ((src[ip + 1] & 255) << 8);
            ip += 2;
            require(distance > 0 && distance <= op);
            len = (token & 15) + 4;
            if (len == 19) {
                int n;
                do {
                    require(ip < size);
                    n = src[ip++] & 255;
                    len += n;
                } while (n == 255);
            }
            require(len <= expected - op);
            int from = op - distance;
            while (len > 0) {
                int n = Math.min(op - from, len);
                System.arraycopy(dst, from, dst, op, n);
                op += n;
                len -= n;
            }
        }
        require(op == expected);
    }

    private static void copy(InputStream in, OutputStream out, int count, byte[] buffer) throws IOException {
        while (count > 0) {
            int n = in.read(buffer, 0, Math.min(buffer.length, count));
            require(n > 0);
            out.write(buffer, 0, n);
            count -= n;
        }
    }

    private static String fileName(DataInputStream in) throws IOException {
        StringBuilder name = new StringBuilder();
        for (int i = 0; i < 128; ++i) {
            int c = in.readUnsignedByte();
            if (c == 0) {
                String file = name.toString();
                require(MANAGED.contains(file) || file.equals("RuntimeInitializeOnLoads.json") || file.equals("ScriptingAssemblies.json")
                        || file.equals("resources.resource") || file.equals("sharedassets0.resource")
                        || file.equals("app.info"));
                return file;
            }
            name.append((char) c);
        }
        throw new IOException("资源文件名过长");
    }

    private static void expand(DataInputStream in, File game, AssetManager assets, OutputStream out,
                               int total, IntConsumer progress) throws IOException {
        byte[] temp = new byte[BUFFER];
        try (FileInputStream bundle = new FileInputStream(GameFiles.below(game, "data.unity3d"))) {
            Blocks blocks = new Blocks(in, bundle);
            int written = 0;
            int reported = -1;
            for (;;) {
                if (Thread.currentThread().isInterrupted()) throw new IOException("已取消准备资源");
                int op = in.readUnsignedByte();
                if (op == 0) {
                    require(written == total && blocks.complete() && in.read() == -1);
                    break;
                }
                int length = in.readInt();
                require(length > 0 && length <= (op == 3 ? MAX_SIZE : total - written));
                if (op == 4 || op == 5) {
                    try (InputStream src = op == 4
                            ? new FileInputStream(GameFiles.below(game, fileName(in)))
                            : assets.open("fusion.default")) {
                        copy(src, out, length, temp);
                        require(src.read() == -1);
                    }
                    written += length;
                } else {
                    while (length > 0) {
                        if (Thread.currentThread().isInterrupted()) throw new IOException("已取消准备资源");
                        int n = Math.min(temp.length, length);
                        switch (op) {
                            case 1: copy(in, out, n, temp); break;
                            case 2: blocks.consume(n, out, null); break;
                            case 3: blocks.consume(n, null, null); break;
                            case 6:
                                in.readFully(temp, 0, n);
                                blocks.consume(n, out, temp);
                                break;
                            default: throw new IOException("无法识别的资源操作");
                        }
                        length -= n;
                        if (op != 3) written += n;
                        int percent = (int) (written * 100L / total);
                        if (percent > reported) {
                            progress.accept(percent);
                            reported = percent;
                        }
                    }
                }
            }
        }
    }

    static MessageDigest digest() {
        try {
            return MessageDigest.getInstance("SHA-256");
        } catch (NoSuchAlgorithmException e) {
            throw new AssertionError(e);
        }
    }

    private static byte[] stamp(byte[] expected, File file) {
        return java.nio.ByteBuffer.allocate(expected.length + 8).put(expected).putLong(file.lastModified()).array();
    }

    static void build(File recipe, File bundleDir, AssetManager assets, File archive,
                      IntConsumer progress) throws IOException {
        File dir = archive.getParentFile();
        File temporary = new File(dir, "data.next");
        File marker = new File(dir, "data.sha256");
        File nextMarker = new File(dir, "data.sha256.next");
        require(nextMarker.equals(nextMarker.getCanonicalFile()));
        require(temporary.equals(temporary.getCanonicalFile()) && marker.equals(marker.getCanonicalFile())
                && archive.equals(archive.getCanonicalFile()));
        try (DataInputStream input = new DataInputStream(new BufferedInputStream(new FileInputStream(recipe)))) {
            byte[] prefix = new byte[8];
            input.readFully(prefix);
            require(Arrays.equals(prefix, MAGIC));
            int size = input.readInt();
            require(size > 0 && size <= MAX_SIZE);
            byte[] expected = new byte[32];
            input.readFully(expected);
            Files.deleteIfExists(temporary.toPath());
            Files.deleteIfExists(nextMarker.toPath());
            // An interrupted write, stale marker, or a changed archive of
            // the same size must not be treated as a completed install.
            if (archive.isFile() && archive.length() == size && marker.length() == expected.length + 8
                    && Arrays.equals(Files.readAllBytes(marker.toPath()), stamp(expected, archive))) return;
            if (dir.getUsableSpace() < size + 64L * 1024 * 1024) {
                throw new IOException("首次转换需要约 1.3 GB 可用存储空间");
            }
            MessageDigest hash = digest();
            try {
                try (DataInputStream plan = new DataInputStream(
                        new BufferedInputStream(new InflaterInputStream(input), BUFFER));
                     FileOutputStream file = new FileOutputStream(temporary);
                     OutputStream output = new BufferedOutputStream(new DigestOutputStream(file, hash), BUFFER)) {
                    expand(plan, bundleDir, assets, output, size, progress);
                    output.flush();
                    file.getFD().sync();
                }
                require(temporary.length() == size && MessageDigest.isEqual(expected, hash.digest()));
                Files.write(nextMarker.toPath(), stamp(expected, temporary));
                Files.move(temporary.toPath(), archive.toPath(), StandardCopyOption.ATOMIC_MOVE,
                        StandardCopyOption.REPLACE_EXISTING);
                Files.move(nextMarker.toPath(), marker.toPath(), StandardCopyOption.ATOMIC_MOVE,
                        StandardCopyOption.REPLACE_EXISTING);
            } finally {
                Files.deleteIfExists(temporary.toPath());
                Files.deleteIfExists(nextMarker.toPath());
            }
        }
    }
}
