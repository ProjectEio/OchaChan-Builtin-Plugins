package dev.ocha;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.Color;
import android.os.Bundle;
import android.os.ResultReceiver;
import android.os.SystemClock;
import android.system.Os;
import android.system.OsConstants;
import android.util.Log;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.lang.reflect.InvocationTargetException;
import java.nio.ByteBuffer;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.Locale;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.atomic.AtomicReference;

/** Runs only on explicit launch inside PluginHostActivity (:plugin process). */
public final class FusionActivity implements PluginActivityDelegate {
    private static final String TAG = "FusionPlayer";
    private Activity activity;
    private File pluginDir;
    private File expansionDir;
    private Thread preparation;
    private enum Phase { STOPPED, STARTED, RESUMED }
    private Phase phase = Phase.STOPPED;
    private AlertDialog exitDialog;
    private FrameLayout surface;
    private LinearLayout loading;
    private TextView stage;
    private ProgressBar progress;
    private long launchStartMs;
    private boolean runtimePrepared;
    private boolean cacheFlushScheduled;
    protected View mUnityPlayer;

    private static native boolean prepare(String runtime, String data, String cacheDir, ByteBuffer snapshot);
    private static native int status();
    private static native void flush();

    public FusionActivity() {}

    // Unity resolves its expansion through these standard Android APIs.
    @Override public File getObbDir() {
        return expansionDir;
    }

    @Override public File[] getObbDirs() {
        return expansionDir != null ? new File[]{expansionDir} : null;
    }

    private static void writeStamp(File stampFile, String content) throws IOException {
        File tmp = new File(stampFile.getParentFile(), stampFile.getName() + ".tmp");
        Files.writeString(tmp.toPath(), content, StandardCharsets.UTF_8);
        Files.move(tmp.toPath(), stampFile.toPath(), StandardCopyOption.ATOMIC_MOVE,
                StandardCopyOption.REPLACE_EXISTING);
    }

    private static ByteBuffer mapAssembly(File file, long size) throws IOException {
        try (FileInputStream f = new FileInputStream(file)) {
            FileChannel channel = f.getChannel();
            if (channel.size() != size) throw new IOException("文件长度不匹配 " + file.getName());
            return channel.map(FileChannel.MapMode.READ_ONLY, 0, size);
        }
    }

    private static void copyManaged(File data, File root) throws IOException {
        File stampFile = new File(root, "il2cpp_data.ready");
        StringBuilder expected = new StringBuilder();
        boolean cacheHit = true;
        for (String name : FusionArchive.MANAGED) {
            File src = GameFiles.below(data, name);
            File dest = new File(root, name);
            long srcLen = src.length();
            if (!src.isFile() || srcLen > 16 * 1024 * 1024)
                throw new IOException("无效的 IL2CPP 数据");
            expected.append(name).append(':').append(srcLen).append(':').append(src.lastModified()).append('\n');
            if (!dest.isFile() || dest.length() != srcLen) {
                cacheHit = false;
            }
        }
        String stampText = expected.toString();
        if (cacheHit && stampFile.isFile()) {
            try {
                if (stampText.equals(Files.readString(stampFile.toPath(), StandardCharsets.UTF_8))) {
                    return;
                }
            } catch (IOException ignored) {
                // Re-copy below.
            }
        }
        for (String name : FusionArchive.MANAGED) {
            File src = GameFiles.below(data, name);
            File dest = new File(root, name);
            if (!dest.equals(dest.getCanonicalFile()) || src.length() > 16 * 1024 * 1024)
                throw new IOException("无效的 IL2CPP 数据");
            Files.createDirectories(dest.getParentFile().toPath());
            Files.copy(src.toPath(), dest.toPath(), StandardCopyOption.REPLACE_EXISTING);
        }
        writeStamp(stampFile, stampText);
    }

    private static void reuseExistingObb(File cache, File recipe, File target, String pkg) {
        if (target.isFile() || !cache.isDirectory()) return;
        File[] files = cache.listFiles();
        if (files == null) return;
        String suffix = "." + pkg + ".obb";
        for (File candidate : files) {
            String name = candidate.getName();
            if (!name.startsWith("main.") || !name.endsWith(suffix) || candidate.equals(target)) continue;
            if (!FusionArchive.hasValidArchive(recipe, candidate)) continue;
            try {
                Files.move(candidate.toPath(), target.toPath(), StandardCopyOption.ATOMIC_MOVE,
                        StandardCopyOption.REPLACE_EXISTING);
                Log.i(TAG, "Reused existing OBB " + name + " -> " + target.getName());
                return;
            } catch (IOException e) {
                Log.w(TAG, "Failed to reuse OBB " + name, e);
            }
        }
    }

    private void setup() {
        try {
            long t0 = SystemClock.elapsedRealtime();
            if (Os.sysconf(OsConstants._SC_PAGESIZE) != 4096L)
                throw new IOException("当前融合版插件需要 4 KB 内存页，此设备暂不支持");
            Intent intent = activity.getIntent();
            GameFiles game = new GameFiles(activity, intent.getStringExtra("game"),
                    intent.getStringExtra("entry"));
            if (!game.entry.getName().equals("PlantsVsZombiesRH.exe"))
                throw new IOException("请选择融合版 4.2 原版游戏目录");
            File root = game.saves("pvzfusion");
            File cache = game.saves("pvzfusion-cache");
            File fexCache = new File(cache, "fex-cache");
            Files.createDirectories(fexCache.toPath());
            File plugin = GameFiles.below(pluginDir, "pvzfusion.so");
            File recipe = GameFiles.below(pluginDir, "assets/fusion42.dat");
            File defaultResources = GameFiles.below(pluginDir, "android/assets/fusion.default");
            File folder = game.entry.getParentFile();
            File data = new File(folder, "PlantsVsZombiesRH_Data");
            if (!data.equals(data.getCanonicalFile())) throw new IOException("资源目录无效");
            File dllFile = GameFiles.below(folder, "GameAssembly.dll");
            File il2cppLib = GameFiles.below(pluginDir, "libil2cpp.so");
            File mainLib = GameFiles.below(pluginDir, "libmain.so");
            File unityLib = GameFiles.below(pluginDir, "libunity.so");

            // Parallel lane A (FEX + GameAssembly + DllMain) overlapped with
            // Parallel lane B (OBB validation + UnityPlayer class + 24MB libunity.so preload).
            final AtomicReference<Throwable> laneError = new AtomicReference<>();
            final AtomicReference<Class<?>> unityClassRef = new AtomicReference<>();
            final CountDownLatch fexReady = new CountDownLatch(1);
            final long[] timings = new long[4]; // [0]=fexMs, [1]=obbMs, [2]=unityLoadMs, [3]=managedMs

            Thread assetLane = new Thread(() -> {
                try {
                    long tObb0 = SystemClock.elapsedRealtime();
                    long version = activity.getPackageManager()
                            .getPackageInfo(activity.getPackageName(), 0).getLongVersionCode();
                    File target = new File(cache, "main." + version + "." + activity.getPackageName() + ".obb");
                    reuseExistingObb(cache, recipe, target, activity.getPackageName());
                    FusionArchive.build(recipe, data, defaultResources, target, percent ->
                            activity.runOnUiThread(() -> showStage("正在准备资源 " + percent + "%", percent)));
                    timings[1] = SystemClock.elapsedRealtime() - tObb0;

                    long tUni0 = SystemClock.elapsedRealtime();
                    Class<?> cls = Class.forName("com.unity3d.player.UnityPlayer", true, getClass().getClassLoader());
                    unityClassRef.set(cls);
                    // Wait for FEX DllMain + beforePlayerLoad() before loading libunity.so so signal handlers never race.
                    fexReady.await();
                    if (laneError.get() == null) {
                        System.load(mainLib.getAbsolutePath());
                        System.load(unityLib.getAbsolutePath());
                    }
                    timings[2] = SystemClock.elapsedRealtime() - tUni0;
                } catch (Throwable e) {
                    laneError.compareAndSet(null, e);
                }
            }, "FusionAssetPrep");
            assetLane.start();

            try {
                long tFex0 = SystemClock.elapsedRealtime();
                System.load(il2cppLib.getAbsolutePath());
                ByteBuffer dll = mapAssembly(dllFile, 62642176L);
                long tMan0 = SystemClock.elapsedRealtime();
                copyManaged(data, root);
                timings[3] = SystemClock.elapsedRealtime() - tMan0;
                String cachePath = fexCache.getAbsolutePath();
                if (!cachePath.endsWith("/")) cachePath += "/";
                if (!prepare(plugin.getAbsolutePath(), root.getAbsolutePath(), cachePath, dll))
                    throw new IOException("无法初始化融合版运行库，请检查 ARM64 和 4 KB 内存页支持");
                runtimePrepared = true;
                timings[0] = SystemClock.elapsedRealtime() - tFex0;
            } catch (Throwable e) {
                laneError.compareAndSet(null, e);
            } finally {
                fexReady.countDown();
            }

            assetLane.join();
            Throwable err = laneError.get();
            if (err != null) {
                activity.runOnUiThread(() -> fail(err));
                return;
            }
            long tTotal = SystemClock.elapsedRealtime() - t0;
            Log.i(TAG, String.format(Locale.ROOT,
                    "parallel setup done: total=%dms fex=%dms managed=%dms obb=%dms unityLoad=%dms",
                    tTotal, timings[0], timings[3], timings[1], timings[2]));
            final Class<?> playerClass = unityClassRef.get();
            activity.runOnUiThread(() -> attach(cache, playerClass));
        } catch (Throwable e) {
            activity.runOnUiThread(() -> fail(e));
        }
    }

    private void attach(File cache, Class<?> player) {
        if (activity.isFinishing() || activity.isDestroyed()) return;
        try {
            long t0 = SystemClock.elapsedRealtime();
            expansionDir = cache;
            activity.getIntent().putExtra("unity", "-force-gles31 -nolog");
            mUnityPlayer = (View) player.getConstructor(android.content.Context.class).newInstance(activity);
            surface.addView(mUnityPlayer, 0, new FrameLayout.LayoutParams(-1, -1));
            mUnityPlayer.requestFocus();
            if (phase != Phase.STOPPED) send("onStart", null, null);
            if (phase == Phase.RESUMED) send("onResume", null, null);
            if (activity.hasWindowFocus()) send("windowFocusChanged", Boolean.TYPE, true);
            long tAttach = SystemClock.elapsedRealtime();
            Log.i(TAG, String.format(Locale.ROOT, "attach done: unityInit=%dms fromOnCreate=%dms",
                    tAttach - t0, tAttach - launchStartMs));
            surface.postDelayed(this::watch, 16);
        } catch (Exception | LinkageError e) {
            fail(e);
        }
    }

    private void flushAsync() {
        if (!runtimePrepared) return;
        new Thread(FusionActivity::flush, "FexCacheFlush").start();
    }

    private void watch() {
        if (activity.isFinishing() || activity.isDestroyed()) return;
        int state = status();
        if (state < 0) {
            fail(new IOException("融合版脚本运行中断，请查看 Fusion64 日志"));
            return;
        }
        if (loading != null && state == 1) {
            surface.removeView(loading);
            loading = null;
            stage = null;
            progress = null;
            Log.i(TAG, String.format(Locale.ROOT, "Unity render loop started (%dms from onCreate)",
                    SystemClock.elapsedRealtime() - launchStartMs));
            activity.setResult(Activity.RESULT_OK);
            ResultReceiver receiver = activity.getIntent().getParcelableExtra("frame", ResultReceiver.class);
            if (receiver != null) receiver.send(1, null);
            if (!cacheFlushScheduled) {
                cacheFlushScheduled = true;
                surface.postDelayed(this::flushAsync, 2500);
                surface.postDelayed(this::flushAsync, 8000);
            }
        }
        surface.postDelayed(this::watch, loading == null ? 1500 : 16);
    }

    private void showStage(String text, int value) {
        if (stage == null || progress == null) return;
        stage.setText(text);
        progress.setIndeterminate(value < 0);
        if (value >= 0) progress.setProgress(value);
    }

    @Override public void onCreate(Activity host, File pluginDir, Bundle saved) {
        this.activity = host;
        this.pluginDir = pluginDir;
        this.launchStartMs = SystemClock.elapsedRealtime();
        host.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        host.getWindow().getDecorView().setSystemUiVisibility(5894);
        surface = new FrameLayout(host);
        loading = new LinearLayout(host);
        loading.setOrientation(LinearLayout.VERTICAL);
        loading.setGravity(Gravity.CENTER);
        loading.setBackgroundColor(Color.rgb(20, 31, 28));
        loading.setClickable(true);
        TextView title = new TextView(host);
        title.setText("植物大战僵尸融合版 4.2");
        title.setTextSize(21);
        title.setGravity(Gravity.CENTER);
        title.setTextColor(Color.WHITE);
        loading.addView(title);
        stage = new TextView(host);
        stage.setTextColor(Color.rgb(180, 212, 188));
        stage.setTextSize(14);
        stage.setGravity(Gravity.CENTER);
        int unit = (int) (host.getResources().getDisplayMetrics().density * 8);
        stage.setPadding(0, unit * 2, 0, unit);
        loading.addView(stage);
        progress = new ProgressBar(host, null, android.R.attr.progressBarStyleHorizontal);
        loading.addView(progress, 32 * unit, -2);
        showStage("正在校验游戏版本", -1);
        surface.addView(loading, new FrameLayout.LayoutParams(-1, -1));
        host.setContentView(surface);
        preparation = new Thread(this::setup, "FusionResources");
        preparation.start();
    }

    private void fail(Throwable e) {
        if (activity.isFinishing() || activity.isDestroyed()) return;
        Throwable error = e instanceof InvocationTargetException && e.getCause() != null ? e.getCause() : e;
        Log.e(TAG, "Game launch", error);
        activity.setResult(Activity.RESULT_CANCELED, new Intent().putExtra("error", error.getMessage()));
        activity.finish();
    }

    private void send(String method, Class<?> type, Object arg) {
        View view = mUnityPlayer;
        if (view == null) return;
        try {
            if (type == null) view.getClass().getMethod(method).invoke(view);
            else view.getClass().getMethod(method, type).invoke(view, arg);
        } catch (ReflectiveOperationException e) {
            fail(e);
        }
    }

    @Override public void onStart() {
        phase = Phase.STARTED;
        send("onStart", null, null);
    }

    @Override public void onResume() {
        phase = Phase.RESUMED;
        send("onResume", null, null);
    }

    @Override public void onPause() {
        phase = Phase.STARTED;
        send("onPause", null, null);
        flushAsync();
    }

    @Override public void onStop() {
        phase = Phase.STOPPED;
        send("onStop", null, null);
    }

    @Override public void onWindowFocusChanged(boolean focus) {
        send("windowFocusChanged", Boolean.TYPE, focus);
    }

    @Override public void onConfigurationChanged(Configuration config) {
        send("configurationChanged", Configuration.class, config);
    }

    @Override public void onLowMemory() {
        send("lowMemory", null, null);
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        return mUnityPlayer != null && mUnityPlayer.onTouchEvent(e);
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK) {
            if (event.getAction() == KeyEvent.ACTION_UP && !event.isCanceled()) confirmExit();
            return true;
        }
        return false;
    }

    @Override public void onBackPressed() { confirmExit(); }

    private void confirmExit() {
        if (activity.isFinishing() || activity.isDestroyed()
                || (exitDialog != null && exitDialog.isShowing())) return;
        exitDialog = new AlertDialog.Builder(activity)
                .setMessage(loading == null ? "返回 OchaChan？未保存的进度将丢失。" : "取消启动？")
                .setNegativeButton("继续", null)
                .setPositiveButton("返回", (dialog, which) -> {
                    activity.setResult(Activity.RESULT_OK);
                    activity.finish();
                }).show();
    }

    @Override public void onDestroy() {
        if (exitDialog != null) exitDialog.dismiss();
        if (preparation != null) preparation.interrupt();
        if (runtimePrepared) flush();
        send("destroy", null, null);
        mUnityPlayer = null;
    }
}
