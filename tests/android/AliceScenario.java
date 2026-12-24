package dev.ocha;

import android.content.Context;
import android.content.ContextWrapper;
import android.content.res.AssetManager;
import android.content.res.Resources;
import android.os.Looper;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;
import org.libsdl.app.HIDDeviceManager;
import org.libsdl.app.SDL;
import org.libsdl.app.SDLActivity;

/** Run the packaged ARM64 VMs with upstream headless scenario settings, one process per game. */
public final class AliceScenario {
    public static void main(String[] args) throws IOException {
        File dir = new File(args[0]);
        File game = new File(dir, args[1]);
        File entry = new File(new File(game, "data"), Files.readString(new File(game, "launch.txt").toPath()));
        File saves = new File(game, "system3");
        Files.createDirectories(saves.toPath());
        AliceRuntime runtime = AliceRuntime.select("system3", entry);
        List<String> command = new ArrayList<>(List.of(runtime.arguments(entry, saves.getPath())));
        String font = new File(dir, "MTLc3m.ttf").getPath();
        if (runtime == AliceRuntime.SYSTEM3) {
            String id = args[1].equals("gakuen_king") ? args[1] : args[1] + "_generic";
            command.addAll(List.of("-game", id, "-encoding", "utf8", "-fontfile", font));
        } else {
            if (!command.contains("system39")) throw new AssertionError("Missing System 3.9 save format");
            command.addAll(List.of("-M0", "-renderer", "software", "-ttfont_gothic", font,
                    "-ttfont_mincho", font));
        }
        command.addAll(List.of("-texthook", "print"));
        if (Looper.myLooper() == null) Looper.prepareMainLooper();
        String library = new File(dir, "lib" + runtime.library + ".so").getPath();
        System.load(new File(dir, "libSDL2.so").getPath());
        System.load(library);
        SDL.setupJNI();
        SDL.initialize();
        HIDDeviceManager.acquire(null);
        SDL.setContext(new ContextWrapper(null) {
            @Override public Resources getResources() { return Resources.getSystem(); }
            @Override public AssetManager getAssets() { return getResources().getAssets(); }
            @Override public File getFilesDir() { return dir; }
            @Override public File getCacheDir() { return dir; }
            @Override public Context getApplicationContext() { return this; }
            @Override public Object getSystemService(String name) { return null; }
        });
        SDLActivity.nativeSetenv("SDL_JOYSTICK_HIDAPI", "0");
        SDLActivity.nativeSetenv("SDL_VIDEODRIVER", "dummy");
        SDLActivity.nativeSetenv("SDL_AUDIODRIVER", "dummy");
        SDLActivity.nativeSetenv("SDL_RENDER_DRIVER", "software");
        int status = SDLActivity.nativeRunMain(library, "SDL_main", command.toArray(String[]::new));
        System.exit(status);
    }
}
