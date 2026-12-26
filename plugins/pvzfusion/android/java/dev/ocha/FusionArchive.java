package dev.ocha;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.DataInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.Arrays;
import java.util.List;
import java.util.function.IntConsumer;
import java.util.zip.CRC32;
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

    private static void expand(DataInputStream in, File game, File defaultResources, OutputStream out,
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
                            : new FileInputStream(defaultResources)) {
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

    private static final int NORMALIZE_VERSION = 2;

    private static byte[] stamp(byte[] expected, File file) {
        return ByteBuffer.allocate(expected.length + 12)
                .put(expected).putLong(file.lastModified()).putInt(NORMALIZE_VERSION).array();
    }

    private static byte[] readRecipeHeader(File recipe, int[] outSize) throws IOException {
        try (DataInputStream input = new DataInputStream(new BufferedInputStream(new FileInputStream(recipe)))) {
            byte[] prefix = new byte[8];
            input.readFully(prefix);
            require(Arrays.equals(prefix, MAGIC));
            int size = input.readInt();
            require(size > 0 && size <= MAX_SIZE);
            byte[] expected = new byte[32];
            input.readFully(expected);
            outSize[0] = size;
            return expected;
        }
    }

    static boolean hasValidArchive(File recipe, File archive) {
        try {
            if (!archive.isFile()) return false;
            int[] size = new int[1];
            byte[] expected = readRecipeHeader(recipe, size);
            if (archive.length() != size[0]) return false;
            File marker = new File(archive.getParentFile(), "data.sha256");
            return marker.isFile() && Arrays.equals(Files.readAllBytes(marker.toPath()), stamp(expected, archive));
        } catch (IOException ignored) {
            return false;
        }
    }

    static void build(File recipe, File bundleDir, File defaultResources, File archive,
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
            if (archive.isFile() && archive.length() == size && marker.isFile()
                    && Arrays.equals(Files.readAllBytes(marker.toPath()), stamp(expected, archive))) {
                return;
            }
            if (dir.getUsableSpace() < size + 64L * 1024 * 1024) {
                throw new IOException("首次转换需要约 1.3 GB 可用存储空间");
            }
            try {
                try (DataInputStream plan = new DataInputStream(
                        new BufferedInputStream(new InflaterInputStream(input), BUFFER));
                     FileOutputStream file = new FileOutputStream(temporary);
                     OutputStream output = new BufferedOutputStream(file, BUFFER)) {
                    expand(plan, bundleDir, defaultResources, output, size, progress);
                    output.flush();
                    file.getFD().sync();
                }
                require(temporary.length() == size);
                Files.move(temporary.toPath(), archive.toPath(), StandardCopyOption.ATOMIC_MOVE,
                        StandardCopyOption.REPLACE_EXISTING);
                normalizeSerializedVersion(archive, "2022.3.62f1c1", "2022.3.62f1");
                Files.write(nextMarker.toPath(), stamp(expected, archive));
                Files.move(nextMarker.toPath(), marker.toPath(), StandardCopyOption.ATOMIC_MOVE,
                        StandardCopyOption.REPLACE_EXISTING);
            } finally {
                Files.deleteIfExists(temporary.toPath());
                Files.deleteIfExists(nextMarker.toPath());
            }
        }
    }

    /**
     * Rewrites Unity SerializedFile v22 version strings inside uncompressed OBB
     * entries in place (e.g. "2022.3.62f1c1" -> "2022.3.62f1") while preserving
     * dataOffset and updating entry CRC32s. Safe and idempotent on cache hits.
     */
    static void normalizeSerializedVersion(File obb, String fromVersion, String toVersion) throws IOException {
        byte[] oldVer = (fromVersion + "\0").getBytes(StandardCharsets.US_ASCII);
        byte[] newVer = (toVersion + "\0").getBytes(StandardCharsets.US_ASCII);
        if (newVer.length > oldVer.length) throw new IOException("目标版本字符串过长");
        try (RandomAccessFile raf = new RandomAccessFile(obb, "rw")) {
            long fileLen = raf.length();
            int scanLen = (int) Math.min(fileLen, 65558);
            byte[] tail = new byte[scanLen];
            raf.seek(fileLen - scanLen);
            raf.readFully(tail);
            int eocd = -1;
            for (int i = scanLen - 22; i >= 0; --i) {
                if (tail[i] == 0x50 && tail[i + 1] == 0x4b && tail[i + 2] == 0x05 && tail[i + 3] == 0x06) {
                    int commentLen = (tail[i + 20] & 0xff) | ((tail[i + 21] & 0xff) << 8);
                    if (i + 22 + commentLen == scanLen) {
                        eocd = i;
                        break;
                    }
                }
            }
            require(eocd >= 0);
            ByteBuffer eocdBuf = ByteBuffer.wrap(tail, eocd, 22).slice().order(ByteOrder.LITTLE_ENDIAN);
            int totalEntries = eocdBuf.getShort(10) & 0xffff;
            long cdSize = eocdBuf.getInt(12) & 0xffffffffL;
            long cdOffset = eocdBuf.getInt(16) & 0xffffffffL;
            require(cdOffset + cdSize <= fileLen && cdSize <= 4 * 1024 * 1024);
            byte[] cd = new byte[(int) cdSize];
            raf.seek(cdOffset);
            raf.readFully(cd);
            ByteBuffer cdBuf = ByteBuffer.wrap(cd).order(ByteOrder.LITTLE_ENDIAN);
            int pos = 0;
            boolean dirty = false;
            byte[] ioBuf = new byte[262144];
            for (int i = 0; i < totalEntries; ++i) {
                require(pos + 46 <= cd.length && cdBuf.getInt(pos) == 0x02014b50);
                int method = cdBuf.getShort(pos + 10) & 0xffff;
                long compSize = cdBuf.getInt(pos + 20) & 0xffffffffL;
                long uncompSize = cdBuf.getInt(pos + 24) & 0xffffffffL;
                int nameLen = cdBuf.getShort(pos + 28) & 0xffff;
                int extraLen = cdBuf.getShort(pos + 30) & 0xffff;
                int commentLen = cdBuf.getShort(pos + 32) & 0xffff;
                long localOff = cdBuf.getInt(pos + 42) & 0xffffffffL;
                int entryPos = pos;
                pos += 46 + nameLen + extraLen + commentLen;
                if (method != 0 || compSize != uncompSize || uncompSize < 0x48) continue;
                byte[] lfh = new byte[30];
                raf.seek(localOff);
                raf.readFully(lfh);
                ByteBuffer lfhBuf = ByteBuffer.wrap(lfh).order(ByteOrder.LITTLE_ENDIAN);
                require(lfhBuf.getInt(0) == 0x04034b50);
                int lName = lfhBuf.getShort(26) & 0xffff;
                int lExtra = lfhBuf.getShort(28) & 0xffff;
                long dataStart = localOff + 30 + lName + lExtra;
                if (dataStart + uncompSize > fileLen) continue;
                byte[] head = new byte[0x48];
                raf.seek(dataStart);
                raf.readFully(head);
                if (matchesAt(head, 0x30, newVer)) {
                    if (matchesEntryName(cd, entryPos, nameLen, "assets/bin/Data/globalgamemanagers")) {
                        ByteBuffer hdr = ByteBuffer.wrap(head).order(ByteOrder.BIG_ENDIAN);
                        int metaLen = hdr.getInt(0x14);
                        long fileSize = hdr.getLong(0x18);
                        long dataOff = hdr.getLong(0x20);
                        byte[] metaBlock = new byte[(int) dataOff];
                        raf.seek(dataStart);
                        raf.readFully(metaBlock);
                        if (stripChinaBuildSettings(raf, dataStart, dataOff, fileSize, metaBlock, newVer)) {
                            updateEntryCrc(raf, localOff, cdBuf, entryPos, dataStart, uncompSize, dataOff, metaBlock, ioBuf);
                            dirty = true;
                        }
                    }
                    continue;
                }
                if (!matchesAt(head, 0x30, oldVer)) continue;
                ByteBuffer hdr = ByteBuffer.wrap(head).order(ByteOrder.BIG_ENDIAN);
                int ver = hdr.getInt(0x08);
                int metaLen = hdr.getInt(0x14);
                long fileSize = hdr.getLong(0x18);
                long dataOff = hdr.getLong(0x20);
                if (ver != 22 || fileSize != uncompSize || dataOff > uncompSize || 0x30L + metaLen > dataOff) {
                    throw new IOException("不支持的 SerializedFile 头");
                }
                byte[] metaBlock = new byte[(int) dataOff];
                raf.seek(dataStart);
                raf.readFully(metaBlock);
                byte[] rewritten = rewriteSerializedHeader(metaBlock, metaLen, dataOff, fileSize, oldVer, newVer);
                raf.seek(dataStart);
                raf.write(rewritten);
                if (matchesEntryName(cd, entryPos, nameLen, "assets/bin/Data/globalgamemanagers")) {
                    stripChinaBuildSettings(raf, dataStart, dataOff, fileSize, rewritten, newVer);
                }
                updateEntryCrc(raf, localOff, cdBuf, entryPos, dataStart, uncompSize, dataOff, rewritten, ioBuf);
                dirty = true;
            }
            if (dirty) {
                raf.seek(cdOffset);
                raf.write(cd);
                raf.getFD().sync();
            }
        }
    }

    private static void updateEntryCrc(
            RandomAccessFile raf, long localOff, ByteBuffer cdBuf, int entryPos,
            long dataStart, long uncompSize, long dataOff, byte[] metaBlock, byte[] ioBuf) throws IOException {
        CRC32 crc = new CRC32();
        crc.update(metaBlock);
        raf.seek(dataStart + dataOff);
        long remaining = uncompSize - dataOff;
        while (remaining > 0) {
            int n = raf.read(ioBuf, 0, (int) Math.min(ioBuf.length, remaining));
            require(n > 0);
            crc.update(ioBuf, 0, n);
            remaining -= n;
        }
        int crcVal = (int) crc.getValue();
        raf.seek(localOff + 14);
        raf.write(ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt(crcVal).array());
        cdBuf.putInt(entryPos + 16, crcVal);
    }

    private static boolean matchesEntryName(byte[] cd, int entryPos, int nameLen, String target) {
        byte[] expected = target.getBytes(StandardCharsets.UTF_8);
        if (nameLen != expected.length) return false;
        return matchesAt(cd, entryPos + 46, expected);
    }

    /**
     * Removes the Unity China-only BuildSettings trailing string field between
     * m_AuthToken and m_GraphicsAPIs and trims m_Version to the international tag.
     */
    private static boolean stripChinaBuildSettings(
            RandomAccessFile raf, long dataStart, long dataOff, long fileSize, byte[] rewrittenMeta, byte[] newVer)
            throws IOException {
        ByteBuffer hdr = ByteBuffer.wrap(rewrittenMeta).order(ByteOrder.BIG_ENDIAN);
        int metaLen = hdr.getInt(0x14);
        ByteBuffer le = ByteBuffer.wrap(rewrittenMeta).order(ByteOrder.LITTLE_ENDIAN);
        int cursor = 0x30 + newVer.length;
        int typeCount = le.getInt(cursor + 5);
        cursor += 9;
        for (int t = 0; t < typeCount; ++t) {
            int classId = le.getInt(cursor);
            cursor += 7;
            if (classId == 114) cursor += 16;
            cursor += 16;
        }
        int ocPos = cursor;
        int objCount = le.getInt(ocPos);
        int objs = (ocPos + 4 + 3) & ~3;
        for (int i = 0; i < objCount; ++i) {
            int entry = objs + i * 24;
            long pathId = le.getLong(entry);
            if (pathId != 11) continue;
            long byteStart = le.getLong(entry + 8);
            int byteSize = le.getInt(entry + 16);
            if (byteSize != 224 && byteSize != 204 || byteStart + byteSize > fileSize) return false;
            long absObj = dataStart + dataOff + byteStart;
            byte[] bs = new byte[byteSize];
            raf.seek(absObj);
            raf.readFully(bs);
            ByteBuffer bsb = ByteBuffer.wrap(bs).order(ByteOrder.LITTLE_ENDIAN);
            // Only patch the exact Unity China BuildSettings layout (m_AuthToken at 0x70..0xc4, m_GraphicsAPIs at 0xd8).
            if (bsb.getInt(0x5c) == 13 && matchesAt(bs, 0x60, "2022.3.62f1c1".getBytes(StandardCharsets.US_ASCII))
                    && bsb.getInt(0xc4) == 14 && bsb.getInt(0xd8) == 1 && bsb.getInt(0xdc) == 11) {
                // "2022.3.62f1" (11 chars) aligns to 12 bytes (ends at 0x6c), 4 bytes shorter than "2022.3.62f1c1" (16 bytes).
                byte[] patched = new byte[200];
                System.arraycopy(bs, 0, patched, 0, 0x6c);
                ByteBuffer.wrap(patched).order(ByteOrder.LITTLE_ENDIAN).putInt(0x5c, 11);
                patched[0x6b] = 0;
                System.arraycopy(bs, 0x70, patched, 0x6c, 0xc4 - 0x70);
                System.arraycopy(bs, 0xd8, patched, 0xc0, 8);
                raf.seek(absObj);
                raf.write(patched);
                // Update BuildSettings byteSize in metadata table (both in-memory for CRC and on disk).
                le.putInt(entry + 16, patched.length);
                raf.seek(dataStart + entry + 16);
                raf.write(ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt(patched.length).array());
                require(0x30 + metaLen <= dataOff);
                return true;
            }
            // Handle the intermediate 204-byte layout if a cached OBB already stripped the CN string.
            if (byteSize == 204 && bsb.getInt(0x5c) == 11
                    && matchesAt(bs, 0x60, "2022.3.62f1".getBytes(StandardCharsets.US_ASCII))
                    && bsb.getInt(0x6c) == 0 && bsb.getInt(0x70) == 80
                    && bsb.getInt(0xc4) == 1 && bsb.getInt(0xc8) == 11) {
                byte[] patched = new byte[200];
                System.arraycopy(bs, 0, patched, 0, 0x6c);
                System.arraycopy(bs, 0x70, patched, 0x6c, 0xc4 - 0x70);
                System.arraycopy(bs, 0xc4, patched, 0xc0, 8);
                raf.seek(absObj);
                raf.write(patched);
                le.putInt(entry + 16, patched.length);
                raf.seek(dataStart + entry + 16);
                raf.write(ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt(patched.length).array());
                require(0x30 + metaLen <= dataOff);
                return true;
            }
            return false;
        }
        return false;
    }

    private static boolean matchesAt(byte[] data, int offset, byte[] needle) {
        if (offset + needle.length > data.length) return false;
        for (int i = 0; i < needle.length; ++i) {
            if (data[offset + i] != needle[i]) return false;
        }
        return true;
    }

    private static byte[] rewriteSerializedHeader(
            byte[] buf, int metaLen, long dataOff, long fileSize, byte[] oldVer, byte[] newVer) throws IOException {
        ByteBuffer le = ByteBuffer.wrap(buf).order(ByteOrder.LITTLE_ENDIAN);
        int cursor = 0x30 + oldVer.length;
        int enableTypeTree = buf[cursor + 4] & 0xff;
        int typeCount = le.getInt(cursor + 5);
        require(enableTypeTree == 0 && typeCount >= 0 && typeCount < 100000);
        cursor += 9;
        for (int t = 0; t < typeCount; ++t) {
            int classId = le.getInt(cursor);
            cursor += 7;
            if (classId == 114) cursor += 16;
            cursor += 16;
        }
        int ocPos = cursor;
        int oldObjs = (ocPos + 4 + 3) & ~3;
        long pathId = le.getLong(oldObjs);
        long byteStart = le.getLong(oldObjs + 8);
        long byteSize = le.getInt(oldObjs + 16) & 0xffffffffL;
        require(byteStart == 0 && pathId > 0 && byteSize > 0 && byteSize <= fileSize);

        int middleLen = (ocPos + 4) - (0x30 + oldVer.length);
        int newOcEnd = 0x30 + newVer.length + middleLen;
        int newObjs = (newOcEnd + 3) & ~3;
        int restLen = (0x30 + metaLen) - oldObjs;
        int newMetaLen = newVer.length + middleLen + (newObjs - newOcEnd) + restLen;
        require(0x30 + newMetaLen <= dataOff);

        byte[] out = new byte[(int) dataOff];
        System.arraycopy(buf, 0, out, 0, 0x30);
        ByteBuffer.wrap(out).order(ByteOrder.BIG_ENDIAN).putInt(0x14, newMetaLen);
        int w = 0x30;
        System.arraycopy(newVer, 0, out, w, newVer.length);
        w += newVer.length;
        System.arraycopy(buf, 0x30 + oldVer.length, out, w, middleLen);
        w = newObjs;
        System.arraycopy(buf, oldObjs, out, w, restLen);
        return out;
    }
}
