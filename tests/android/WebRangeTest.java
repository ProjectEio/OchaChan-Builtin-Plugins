package dev.ocha;

import dev.ocha.LocalGameBrowser.ByteRange;

public final class WebRangeTest {
    public static void main(String[] args) {
        assert ByteRange.parse(null, 0).count() == 0;
        assert ByteRange.parse(null, 12).count() == 12;
        assert ByteRange.parse("bytes=0-0", 12).count() == 1;
        assert ByteRange.parse("bytes=9-", 12).header(12).equals("bytes 9-11/12");
        assert ByteRange.parse("bytes=-10", 12).header(12).equals("bytes 2-11/12");
        assert ByteRange.parse("bytes=-50", 12).count() == 12;
        assert ByteRange.parse("bytes=1-99", 12).count() == 11;
        for (String bad : new String[]{"", "bytes=", "bytes=-", "bytes=-0", "bytes=12-",
                "bytes=1-0", "bytes=1-2,4-5", "bytes=9223372036854775808-", "time=0-1"}) {
            try {
                ByteRange.parse(bad, 12);
                throw new AssertionError(bad);
            } catch (IllegalArgumentException expected) {
                // No unbounded or malformed range reaches the file stream.
            }
        }
        System.out.println("PASS WebView empty files, suffixes, open-ended and invalid byte ranges");
    }
}
