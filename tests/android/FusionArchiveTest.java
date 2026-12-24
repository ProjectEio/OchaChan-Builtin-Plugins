package dev.ocha;

import android.content.res.AssetManager;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.Arrays;

/** Host-JVM test for the same streaming code that runs in the Android activity. */
public final class FusionArchiveTest {
    private static void invalid(byte[] compressed, int expected) throws Exception {
        try {
            FusionArchive.decode(compressed, compressed.length, new byte[64], expected);
            throw new AssertionError("Accepted invalid block");
        } catch (IOException required) {}
    }

    public static void main(String[] args) throws Exception {
        byte[] repeat = {0x1b, 35, 1, 0};
        byte[] decoded = new byte[16];
        FusionArchive.decode(repeat, repeat.length, decoded, decoded.length);
        for (byte b : decoded) if (b != 35) throw new AssertionError("Overlap");
        invalid(new byte[]{0x00,0,0}, 4);
        invalid(new byte[]{0x10,12,2,0}, 5);
        invalid(new byte[]{0x10,12,1,0}, 4);
        invalid(new byte[]{(byte) 0xf0}, 15);
        invalid(new byte[]{0x10,12}, 5);
        invalid(new byte[]{0x1f,12,1,0}, 20);
        invalid(new byte[]{0x10,12,1}, 5);
        if (args.length == 0) return;
        File recipe = new File(args[0]);
        File original = new File(args[1]).getCanonicalFile();
        File out = new File(args[2]).getCanonicalFile();
        AssetManager assets = new AssetManager(new File(args[3]));
        AtomicInteger percent = new AtomicInteger(-1);
        FusionArchive.build(recipe, original, assets, out, p -> {
            if (p <= percent.getAndSet(p) || p > 100) throw new AssertionError("Progress");
        });
        if (percent.get() < 90 || !out.isFile()) throw new AssertionError("No expansion");
        File partial = new File(out.getParent(), "data.next");
        File partialStamp = new File(out.getParent(), "data.sha256.next");
        Files.write(partial.toPath(), new byte[]{1});
        Files.write(partialStamp.toPath(), new byte[]{2});
        FusionArchive.build(recipe, original, assets, out, p -> { throw new AssertionError("No cache hit"); });
        if (partial.exists() || partialStamp.exists()) throw new AssertionError("Left interrupted install");
        try (java.io.RandomAccessFile data = new java.io.RandomAccessFile(out, "rw")) {
            data.seek(12345);
            int was = data.readUnsignedByte();
            data.seek(12345);
            data.writeByte(was ^ 1);
        }
        if (!out.setLastModified(out.lastModified() - 30000)) throw new AssertionError("Timestamp");
        percent.set(-1);
        FusionArchive.build(recipe, original, assets, out, percent::set);
        if (percent.get() < 90) throw new AssertionError("Did not repair changed expansion");
        File bad = new File(out.getParent(), "wrong-hash.dat");
        byte[] content = Files.readAllBytes(recipe.toPath());
        content[12] ^= 1;
        Files.write(bad.toPath(), content);
        byte[] marker = Files.readAllBytes(new File(out.getParent(), "data.sha256").toPath());
        try {
            FusionArchive.build(bad, original, assets, out, p -> {});
            throw new AssertionError("Accepted mismatched SHA-256");
        } catch (IOException required) {}
        if (!Arrays.equals(marker, Files.readAllBytes(new File(out.getParent(), "data.sha256").toPath()))
                || new File(out.getParent(), "data.next").exists()) throw new AssertionError("Non-atomic update");
        System.out.println("PASS UnityFS overlap, malformed blocks, full conversion, cache and failed update");
    }
}
