package dev.ocha;

import java.io.*;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;
import java.util.zip.GZIPOutputStream;

import static java.nio.charset.StandardCharsets.US_ASCII;

public final class WebFileTest {
    private static void check(File file, String range, String expected, String contentRange) throws IOException {
        WebFile result = WebFile.open(file, false, range);
        try (InputStream body = result.body()) {
            assert result.partial() == (range != null);
            assert java.util.Objects.equals(contentRange, result.headers().get("Content-Range"));
            assert Integer.toString(expected.length()).equals(result.headers().get("Content-Length"));
            assert "bytes".equals(result.headers().get("Accept-Ranges"));
            assert body.available() == expected.length();
            assert body.skip(-1) == 0;
            assert new String(body.readAllBytes(), US_ASCII).equals(expected);
            assert body.read() == -1 && body.read(new byte[0]) == 0;
        }
        WebFile head = WebFile.open(file, true, range);
        assert head.headers().equals(result.headers()) && head.partial() == result.partial();
        try (InputStream body = head.body()) {
            assert body.read() == -1;
        }
    }

    public static void main(String[] args) throws IOException {
        Path dir = Files.createTempDirectory("ocha-web-");
        Path data = dir.resolve("video.webm"), gzip = dir.resolve("engine.wasm.gz");
        try {
            byte[] bytes = "0123456789".getBytes(US_ASCII);
            Files.write(data, bytes);
            File file = data.toFile();
            check(file, null, "0123456789", null);
            check(file, "bytes=0-0", "0", "bytes 0-0/10");
            check(file, "bytes=2-6", "23456", "bytes 2-6/10");
            check(file, "bytes=9-", "9", "bytes 9-9/10");
            check(file, "bytes=-2", "89", "bytes 8-9/10");
            check(file, "bytes=-20", "0123456789", "bytes 0-9/10");
            check(file, "bytes=7-14", "789", "bytes 7-9/10");
            try (var body = WebFile.open(file, false, "bytes=2-5").body()) {
                assert body.read() == '2' && body.skip(8) == 3 && body.read() == -1;
            }
            for (String bad : new String[]{"", "bytes=", "bytes=-", "bytes=-0", "bytes=10-", "bytes=5-2",
                    "bytes=1-3,5-6", "bytes=+2-3", "bytes=99999999999999999999-", "other=1-2"})
                assert WebFile.open(file, false, bad) == null : bad;
            Files.write(data, new byte[0]);
            check(file, null, "", null);
            assert WebFile.open(file, false, "bytes=0-") == null;

            try (var out = new GZIPOutputStream(Files.newOutputStream(gzip))) {
                out.write(bytes);
            }
            for (boolean head : new boolean[]{false, true}) {
                WebFile decoded = WebFile.open(gzip.toFile(), head, "bytes=2-6");
                assert decoded.name().equals("engine.wasm") && !decoded.partial();
                assert decoded.headers().isEmpty();
                try (var body = decoded.body()) {
                    assert Arrays.equals(body.readAllBytes(), head ? new byte[0] : bytes);
                }
            }
            System.out.println("PASS WebView file ranges, HEAD, empty files and gzip");
        } finally {
            Files.deleteIfExists(data);
            Files.deleteIfExists(gzip);
            Files.delete(dir);
        }
    }
}
