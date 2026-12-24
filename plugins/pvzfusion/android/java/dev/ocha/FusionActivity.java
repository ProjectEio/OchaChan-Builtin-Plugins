package dev.ocha;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.Color;
import android.os.Bundle;
import android.os.ResultReceiver;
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
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.util.Locale;

/** Runs only on explicit launch inside PluginHostActivity (:plugin process). */
public final class FusionActivity implements PluginActivityDelegate {
    private static final String TAG = "FusionPlayer";
    private static final String METADATA = "b98fc5e84b2ce9716773c1ab0a18621991cabbb9bfd23156248371b030ad2563";
    private static final String ASSEMBLY = "e28041c9de2a36f884bd28f7ea16cd8635f7e68dd7cfab8968c3893408871c21";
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
    protected View mUnityPlayer;

    private static native boolean prepare(String runtime, String data, ByteBuffer snapshot);
    private static native int status();

    public FusionActivity() {}

    // Unity resolves its expansion through these standard Android APIs.
    @Override public File getObbDir() {
        return expansionDir;
    }

    @Override public File[] getObbDirs() {
        return expansionDir != null ? new File[]{expansionDir} : null;
    }

    private static ByteBuffer verified(File file, long size, String digest) throws IOException {
        try (FileInputStream f = new FileInputStream(file)) {
            FileChannel channel = f.getChannel();
            if (channel.size() != size) throw new IOException("文件长度不匹配 " + file.getName());
            ByteBuffer src = channel.map(FileChannel.MapMode.READ_ONLY, 0, size);
            MessageDigest hash = FusionArchive.digest();
            hash.update(src.asReadOnlyBuffer());
            StringBuilder hex = new StringBuilder();
            for (byte b : hash.digest()) hex.append(String.format(Locale.ROOT, "%02x", b & 255));
            if (!digest.contentEquals(hex)) throw new IOException("文件校验失败 " + file.getName());
            return src;
        }
    }

    private static void copyManaged(File data, File root) throws IOException {
        for (String name : FusionArchive.MANAGED) {
            File src = GameFiles.below(data, name);
            File dest = new File(root, name);
            if (!dest.equals(dest.getCanonicalFile()) || src.length() > 16 * 1024 * 1024)
                throw new IOException("无效的 IL2CPP 数据");
            Files.createDirectories(dest.getParentFile().toPath());
            Files.copy(src.toPath(), dest.toPath(), StandardCopyOption.REPLACE_EXISTING);
        }
        verified(GameFiles.below(root, "il2cpp_data/Metadata/global-metadata.dat"), 14444160L, METADATA);
    }

    private void setup() {
        try {
            if (Os.sysconf(OsConstants._SC_PAGESIZE) != 4096L)
                throw new IOException("当前融合版插件需要 4 KB 内存页，此设备暂不支持");
            Intent intent = activity.getIntent();
            GameFiles game = new GameFiles(activity, intent.getStringExtra("game"),
                    intent.getStringExtra("entry"));
            if (!game.entry.getName().equals("PlantsVsZombiesRH.exe"))
                throw new IOException("请选择融合版 4.2 原版游戏目录");
            File root = game.saves("pvzfusion");
            File cache = game.saves("pvzfusion-cache");
            File plugin = GameFiles.below(pluginDir, "pvzfusion.so");
            File recipe = GameFiles.below(pluginDir, "assets/fusion42.dat");
            File defaultResources = GameFiles.below(pluginDir, "android/assets/fusion.default");
            File folder = game.entry.getParentFile();
            File data = new File(folder, "PlantsVsZombiesRH_Data");
            if (!data.equals(data.getCanonicalFile())) throw new IOException("资源目录无效");
            ByteBuffer dll = verified(GameFiles.below(folder, "GameAssembly.dll"), 62642176L, ASSEMBLY);
            copyManaged(data, root);
            long version = activity.getPackageManager()
                    .getPackageInfo(activity.getPackageName(), 0).getLongVersionCode();
            File target = new File(cache, "main." + version + "." + activity.getPackageName() + ".obb");
            FusionArchive.build(recipe, data, defaultResources, target, percent ->
                    activity.runOnUiThread(() -> showStage("正在准备资源 " + percent + "%", percent)));
            activity.runOnUiThread(() -> attach(cache, plugin, root, dll));
        } catch (Exception | LinkageError e) {
            activity.runOnUiThread(() -> fail(e));
        }
    }

    private void attach(File cache, File plugin, File root, ByteBuffer dll) {
        if (activity.isFinishing() || activity.isDestroyed()) return;
        try {
            expansionDir = cache;
            showStage("正在加载游戏场景", -1);
            System.load(GameFiles.below(pluginDir, "libil2cpp.so").getAbsolutePath());
            if (!prepare(plugin.getAbsolutePath(), root.getAbsolutePath(), dll))
                throw new IOException("无法初始化融合版运行库，请检查 ARM64 和 4 KB 内存页支持");
            activity.getIntent().putExtra("unity", "-force-gles31 -logFile -");
            Class<?> player = Class.forName("com.unity3d.player.UnityPlayer", true, getClass().getClassLoader());
            mUnityPlayer = (View) player.getConstructor(android.content.Context.class).newInstance(activity);
            surface.addView(mUnityPlayer, 0, new FrameLayout.LayoutParams(-1, -1));
            mUnityPlayer.requestFocus();
            if (phase != Phase.STOPPED) send("onStart", null, null);
            if (phase == Phase.RESUMED) send("onResume", null, null);
            if (activity.hasWindowFocus()) send("windowFocusChanged", Boolean.TYPE, true);
            surface.postDelayed(this::watch, 150);
        } catch (Exception | LinkageError e) {
            fail(e);
        }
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
            Log.i(TAG, "Unity render loop started");
            activity.setResult(Activity.RESULT_OK);
            ResultReceiver receiver = activity.getIntent().getParcelableExtra("frame", ResultReceiver.class);
            if (receiver != null) receiver.send(1, null);
        }
        surface.postDelayed(this::watch, loading == null ? 1500 : 150);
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
        send("destroy", null, null);
        mUnityPlayer = null;
    }
}
