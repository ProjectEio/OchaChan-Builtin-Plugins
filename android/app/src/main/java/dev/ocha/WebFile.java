package dev.ocha;

import java.io.*;
import java.util.HashMap;
import java.util.Map;
import java.util.Objects;
import java.util.regex.Pattern;
import java.util.zip.GZIPInputStream;

/** Local GET and HEAD responses. The caller owns the returned stream. */
record WebFile(String name, Map<String, String> headers, InputStream body) {
    private static final Pattern RANGE = Pattern.compile("bytes=([0-9]*)-([0-9]*)");

    boolean partial() { return headers.containsKey("Content-Range"); }

    static WebFile open(File file, boolean head, String range) throws IOException {
        String name = file.getName();
        boolean compressed = name.endsWith(".wasm.gz") || name.endsWith(".data.gz") || name.endsWith(".js.gz");
        Map<String, String> headers = new HashMap<>();
        long start = 0, count = file.length();
        if (compressed) {
            // Byte offsets and lengths of a gzip file do not describe its decoded bytes.
            name = name.substring(0, name.length() - 3);
        } else {
            headers.put("Accept-Ranges", "bytes");
            if (range != null) {
                var part = parseRange(range, count);
                if (part == null) return null;
                headers.put("Content-Range", "bytes " + part.start + "-" + part.end + "/" + count);
                start = part.start;
                count = part.end - start + 1;
            }
            headers.put("Content-Length", Long.toString(count));
        }
        if (head) return new WebFile(name, headers, InputStream.nullInputStream());
        FileInputStream input = new FileInputStream(file);
        try {
            if (start != 0) input.getChannel().position(start);
            InputStream body = compressed ? new GZIPInputStream(input) : new Chunk(input, count);
            return new WebFile(name, headers, body);
        } catch (IOException e) {
            input.close();
            throw e;
        }
    }

    private record Range(long start, long end) {}

    private static Range parseRange(String header, long size) {
        var m = RANGE.matcher(header);
        if (!m.matches() || size == 0) return null;
        String first = m.group(1), last = m.group(2);
        if (first.isEmpty() && last.isEmpty()) return null;
        try {
            if (first.isEmpty()) {
                long count = Long.parseLong(last);
                return count == 0 ? null : new Range(Math.max(0, size - count), size - 1);
            }
            long start = Long.parseLong(first);
            long end = last.isEmpty() ? size - 1 : Math.min(size - 1, Long.parseLong(last));
            return start > end ? null : new Range(start, end);
        } catch (NumberFormatException overflow) {
            return null;
        }
    }

    private static final class Chunk extends FilterInputStream {
        private long left;
        Chunk(FileInputStream stream, long count) { super(stream); left = count; }
        @Override public int read() throws IOException {
            if (left == 0) return -1;
            int value = in.read();
            if (value != -1) left--;
            return value;
        }
        @Override public int read(byte[] bytes, int offset, int length) throws IOException {
            Objects.checkFromIndexSize(offset, length, bytes.length);
            if (length == 0) return 0;
            if (left == 0) return -1;
            int n = in.read(bytes, offset, (int)Math.min(left, length));
            if (n > 0) left -= n;
            return n;
        }
        @Override public long skip(long amount) throws IOException {
            if (amount <= 0) return 0;
            long n = in.skip(Math.min(left, amount));
            left -= n;
            return n;
        }
        @Override public int available() throws IOException { return (int)Math.min(left, in.available()); }
    }
}
