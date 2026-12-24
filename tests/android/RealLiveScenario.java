package dev.ocha;

import java.io.File;
import java.nio.file.Files;
import java.util.HashSet;
import java.util.concurrent.FutureTask;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import org.rlvm.android.NativeBridge;

/** Preserve the test result in the fixture since the interpreter redirects stdout. */
public final class RealLiveScenario {
    public static void main(String[] args) throws Exception {
        File folder = new File(args[0], args[1]);
        File result = new File(folder, "result");
        try {
            System.load(args[0] + "/libc++_shared.so");
            System.load(args[0] + "/librlvm.so");
            NativeBridge vm = new NativeBridge();
            File home = new File(folder, "reallive");
            Files.createDirectories(home.toPath());
            vm.setDiagnosticsDir(home.getPath());
            String entry = Files.readString(new File(folder, "launch.txt").toPath());
            File boot = new File(new File(folder, "data"), entry);
            boolean graphic = args[1].equals("game17") || args[1].equals("game18");
            // jump_0 normally receives intB[0] from the upstream C++ harness. With
            // a new game it jumps to itself. Verify the real stop path for this case.
            boolean looping = args[1].equals("game20");
            FutureTask<String> task = new FutureTask<>(() -> vm.runScenario(
                    boot.getParent(), graphic || looping ? Integer.MAX_VALUE : 150000));
            new Thread(task).start();
            RealLiveFrame live = new RealLiveFrame();
            HashSet<Integer> signatures = new HashSet<>();
            int ticks = 0;
            while (!task.isDone() && (graphic || looping)) {
                Thread.sleep(32);
                if (live.update(vm)) {
                    int hash = 1;
                    for (int i = 0; i < live.pixels.capacity(); i += 509)
                        hash = 31 * hash + live.pixels.get(i);
                    signatures.add(hash);
                }
                ++ticks;
                if (looping && ticks >= 10) vm.requestStop();
                if (graphic && ticks % 10 == 0) vm.touchEvent(0, 300, 240, 1);
                if (graphic && ticks % 10 == 2) vm.touchEvent(2, 300, 240, 1);
            }
            String report = task.get();
            Matcher m = Pattern.compile("instructions executed = ([1-9][0-9]*)").matcher(report);
            String reason = looping ? "stop reason = stop requested" : "halted = yes";
            if (!m.find() || !report.contains(reason) || !report.contains("RUN OK")
                    || report.contains("EXCEPTION") || !report.contains("global memory saved"))
                throw new AssertionError(report);
            if (args[1].equals("game18") && signatures.size() < 4)
                throw new AssertionError("No visible animation, frames=" + signatures.size());
            RealLiveFrame frame = new RealLiveFrame();
            if (!frame.update(vm) || frame.pixels.remaining() != frame.width * frame.height * 4
                    || frame.update(vm)) throw new AssertionError("Invalid frame or serial");
            File save = new File(home, ".rlvm/OchaTest/global.sav.gz");
            if (save.length() == 0) throw new AssertionError("Missing " + save);
            Files.writeString(result.toPath(), "PASS " + args[1] + " " + m.group() + " "
                    + frame.width + "x" + frame.height + " saved=" + save.length()
                    + " liveFrames=" + signatures.size() + " " + reason);
        } catch (Throwable e) {
            Files.writeString(result.toPath(), "FAIL " + args[1] + " " + e);
            throw e;
        }
    }
}
