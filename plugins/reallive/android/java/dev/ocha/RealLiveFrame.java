package dev.ocha;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import org.rlvm.android.NativeBridge;

/** One reusable native RGBA buffer per game resolution. */
final class RealLiveFrame {
    private int serial = -1;
    int width, height;
    ByteBuffer pixels;

    boolean update(NativeBridge vm) {
        int size = vm.getFrameSize();
        int w = size >>> 16, h = size & 65535;
        if (w == 0 || h == 0 || w > 4096 || h > 4096) return false;
        if (w != width || h != height) {
            pixels = ByteBuffer.allocateDirect(w * h * 4).order(ByteOrder.nativeOrder());
            width = w;
            height = h;
            serial = -1;
        }
        int next = vm.copyFrameToBuffer(pixels, size, serial);
        if (next < 0 || next == serial) return false;
        serial = next;
        pixels.rewind();
        return true;
    }
}
