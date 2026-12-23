package dev.ocha;

import android.app.AlertDialog;
import android.app.Application;
import android.app.Dialog;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.graphics.Color;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.os.ResultReceiver;
import android.view.KeyEvent;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.webkit.WebView;
import android.widget.FrameLayout;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import android.window.OnBackInvokedDispatcher;
import io.github.kichikuou.xsystem4.DeveloperDebugHud;
import io.github.kichikuou.xsystem4.GameModifierBridge;
import java.io.File;
import java.io.IOException;
import java.text.DateFormat;
import java.util.Date;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;
import org.libsdl.app.SDLActivity;

/** Each VM owns a single SDL thread and GL context in the private :system4 process. */
public final class System4Activity extends SDLActivity {
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final ExecutorService io = Executors.newSingleThreadExecutor();
    private boolean ready, pending, skip;
    private int speed = 100;
    private AlertDialog menu;
    private TextView cursor, status;
    private String manual;
    private volatile QuestResume quest;
    private final AliceMidi midi = new AliceMidi();
    private final AliceInput input = new AliceInput(this);

    static void registerPlayers(PlayerRegistry players) {
        players.register("system3", System4Activity::launch);
        players.register("system4", System4Activity::launch);
    }

    static Intent launch(Context context, String id, String engine, String entry,
                         ResultReceiver frame)
            throws IOException {
        GameFiles files = new GameFiles(context, id, entry);
        File boot = files.entry;
        AliceRuntime runtime = AliceRuntime.select(engine, boot);
        File saves = files.saves(engine);
        String help = entry.substring(0, entry.lastIndexOf('/') + 1) + "Manual/index.html";
        return new Intent(context, System4Activity.class).putExtra("game", id)
                .putExtra("runtime", runtime.name())
                .putExtra("manual", new File(files.data, help).isFile() ? help : null)
                .putExtra("boot", boot.getPath()).putExtra("saves", saves.getPath())
                .putExtra("frame", frame);
    }

    private AliceRuntime runtime() {
        return AliceRuntime.valueOf(getIntent().getStringExtra("runtime"));
    }

    @Override protected String[] getLibraries() {
        return new String[]{"SDL2", runtime().library};
    }

    @Override public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        // SDL's resizable window otherwise follows a portrait-held phone.
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    @Override protected String[] getArguments() {
        String saves = getIntent().getStringExtra("saves");
        String boot = getIntent().getStringExtra("boot");
        nativeSetenv("XSYSTEM4_CRASH_LOG_PATH", saves + "/crash.log");
        if (runtime() != AliceRuntime.SYSTEM4)
            return runtime().arguments(new File(boot), saves);
        // SDL calls this on SDLThread before the VM opens the save directory.
        try {
            quest = QuestResume.open(boot, saves);
            if (quest != null) quest.prepare();
        } catch (IOException e) {
            ui.post(() -> toast("中断档处理失败  " + e.getMessage()));
        }
        nativeSetenv("XSYSTEM4_HOME", saves);
        return runtime().arguments(new File(boot), saves);
    }

    @Override protected void onCreate(Bundle state) {
        if (Application.getProcessName().equals(getPackageName() + ":system4"))
            WebView.setDataDirectorySuffix("system4");
        super.onCreate(state);
        if (mBrokenLibraries) return;
        manual = getIntent().getStringExtra("manual");
        cursor = overlay(Gravity.TOP | Gravity.LEFT);
        cursor.setText("◉");
        cursor.setShadowLayer(4f, 0, 0, Color.BLACK);
        status = overlay(Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        status.setBackgroundColor(0xbb131313);
        status.setPadding(30, 12, 30, 12);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        setWindowStyle(true);
        getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::showMenu);
        ui.post(this::checkFrame);
    }

    private TextView overlay(int gravity) {
        TextView text = new TextView(this);
        text.setVisibility(View.INVISIBLE);
        text.setTextColor(Color.WHITE);
        text.setTextSize(16);
        int wrap = ViewGroup.LayoutParams.WRAP_CONTENT;
        addContentView(text, new FrameLayout.LayoutParams(wrap, wrap, gravity));
        return text;
    }

    // SDL_AndroidSendMessage payloads from xsystem4's input and SystemService modules.
    @Override protected boolean onUnhandledMessage(int command, Object param) {
        if (isFinishing() || isDestroyed()) return true;
        int data = param instanceof Number n ? n.intValue() : 0;
        switch (command) {
            case 0x8000 -> showManual();
            case 0x8001 -> {
                status.setText("正在加载…");
                status.setVisibility(data == 0 ? View.INVISIBLE : View.VISIBLE);
            }
            case 0x8002 -> showMenu();
            case 0x8003 -> {
                status.setText((data & 255) == 2 ? "继续按住以跳过" : "长按跳过影片");
                status.setVisibility(data == 0 ? View.INVISIBLE : View.VISIBLE);
            }
            case 0x8004 -> {
                cursor.setVisibility((data & (1 << 28)) != 0 ? View.VISIBLE : View.INVISIBLE);
                cursor.setX(mSurface.getWidth() * ((data & 16383) / 16383f) - cursor.getWidth() / 2f);
                cursor.setY(mSurface.getHeight() * ((data >> 14 & 16383) / 16383f) - cursor.getHeight() / 2f);
            }
            case 0x8005 -> {
                if ((data & 255) == 1 && ready) {
                    switch (data >> 8 & 255) {
                        case 2 -> showMenu();
                        case 6 -> slots(true);
                        case 7 -> slots(false);
                    }
                }
            }
            default -> { return super.onUnhandledMessage(command, param); }
        }
        return true;
    }

    private void showManual() {
        if (manual == null) {
            toast("游戏包没有附带本地说明书");
            return;
        }
        try {
            LocalGameBrowser browser = new LocalGameBrowser(this,
                    getIntent().getStringExtra("game"), manual, this::toast, true);
            // Framesets have no intrinsic height. Give the browser a measured
            // viewport instead of letting AlertDialog wrap its empty content.
            Dialog dialog = new Dialog(this, android.R.style.Theme_Material_NoActionBar_Fullscreen);
            LinearLayout content = new LinearLayout(this);
            content.setOrientation(LinearLayout.VERTICAL);
            browser.getSettings().setBuiltInZoomControls(true);
            browser.getSettings().setDisplayZoomControls(false);
            content.addView(browser, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
            Button close = new Button(this);
            close.setText("返回游戏");
            close.setOnClickListener(v -> dialog.dismiss());
            content.addView(close);
            dialog.setContentView(content);
            dialog.setOnDismissListener(d -> {
                content.removeView(browser);
                browser.destroy();
            });
            dialog.show();
            dialog.getWindow().setLayout(ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT);
            browser.start();
        } catch (IOException e) {
            toast("无法打开游戏说明书");
        }
    }

    private void checkFrame() {
        if (isFinishing() || isDestroyed()) return;
        if (DeveloperDebugHud.nativeGetRenderedFrameCount() < 1) {
            ui.postDelayed(this::checkFrame, 80);
            return;
        }
        ready = true;
        setResult(RESULT_OK);
        ResultReceiver receiver = getIntent().getParcelableExtra("frame", ResultReceiver.class);
        if (receiver != null) receiver.send(RESULT_OK, null);
    }

    @Override public void onBackPressed() {
        showMenu();
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        int key = event.getKeyCode();
        if (ready && (key == KeyEvent.KEYCODE_F5 || key == KeyEvent.KEYCODE_F9
                || key == KeyEvent.KEYCODE_MENU)) {
            if (event.getAction() == KeyEvent.ACTION_UP) {
                if (key == KeyEvent.KEYCODE_MENU) showMenu();
                else slots(key == KeyEvent.KEYCODE_F5);
            }
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    private void showMenu() {
        if (isFinishing() || pending || (menu != null && menu.isShowing())) return;
        if (!ready) {
            confirmExit();
            return;
        }
        String[] items = {"继续游戏", "快速存档", "快速读档", skip ? "关闭快进" : "开启快进",
                "游戏速度  " + speed + "%", "游戏说明书", "退出容器"};
        if (quest != null) {
            items = java.util.Arrays.copyOf(items, 8);
            items[6] = "地图中断档与备份";
            items[7] = "退出容器";
        }
        menu = new AlertDialog.Builder(this).setTitle(runtime().title).setItems(items, (d, i) -> {
            switch (i) {
                case 1, 2 -> slots(i == 1);
                case 3 -> GameModifierBridge.nativeSetCtrlSkip(skip = !skip);
                case 4 -> {
                    int[] rates = {50, 100, 150, 200};
                    new AlertDialog.Builder(this).setTitle("游戏速度")
                            .setItems(new String[]{"0.5×", "1×", "1.5×", "2×"}, (dlg, n) ->
                                    GameModifierBridge.nativeSetGameSpeed(speed = rates[n])).show();
                }
                case 5 -> showManual();
                case 6 -> {
                    if (quest == null) confirmExit();
                    else resumeHistory();
                }
                case 7 -> confirmExit();
            }
        }).show();
    }

    private void resumeHistory() {
        File[] backups = quest.backups();
        DateFormat fmt = DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.MEDIUM);
        String[] rows = new String[backups.length];
        for (int i = 0; i < rows.length; i++) rows[i] = fmt.format(new Date(backups[i].lastModified()));
        AlertDialog.Builder info = new AlertDialog.Builder(this).setTitle("地图中断档")
                .setMessage("在地图左下角选择「系统 → SAVE 中断」并退出。下次启动时，容器会在游戏读取前自动备份。"
                        + "在标题画面选择「中断游戏再开」恢复地图。也可使用快速存档保存当前 3D 场景。")
                .setNegativeButton("返回游戏", null);
        if (rows.length > 0) info.setPositiveButton("选择备份", (d, which) ->
                new AlertDialog.Builder(this).setTitle("恢复中断备份")
                        .setItems(rows, (box, index) -> new AlertDialog.Builder(this)
                                .setMessage("退出并在下次启动时恢复此中断档？当前未保存的进度会丢失。")
                                .setNegativeButton("取消", null)
                                .setPositiveButton("退出并恢复", (dialog, n) -> restore(backups[index]))
                                .show()).show());
        info.show();
    }

    private void restore(File backup) {
        pending = true;
        io.execute(() -> {
            try {
                quest.queue(backup);
                ui.post(this::quitGame);
            } catch (IOException e) {
                ui.post(() -> {
                    pending = false;
                    toast(e.getMessage());
                });
            }
        });
    }

    private void confirmExit() {
        new AlertDialog.Builder(this).setMessage("退出容器？未保存的进度会丢失。")
                .setNegativeButton("继续", null)
                .setPositiveButton("退出", (dlg, i) -> quitGame()).show();
    }

    private void quitGame() {
        pending = true;
        setResult(RESULT_OK);
        // A normal SDL_QUIT may be intercepted by the game's own confirm
        // dialog. Ask the VM to shut down while its surface is still alive.
        if (!mBrokenLibraries && mSDLThread != null && mSDLThread.isAlive()) {
            GameModifierBridge.nativeQuitGame();
            ui.postDelayed(this::finish, 2500);
        } else {
            finish();
        }
    }

    private void slots(boolean save) {
        if (pending) return;
        try {
            JSONArray list = new JSONObject(GameModifierBridge.nativeQuickSaveListJson())
                    .getJSONArray("slots");
            String[] labels = new String[list.length()];
            boolean[] used = new boolean[list.length()], valid = new boolean[list.length()];
            int[] numbers = new int[list.length()];
            DateFormat time = DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT);
            for (int i = 0; i < list.length(); i++) {
                JSONObject item = list.getJSONObject(i);
                numbers[i] = item.getInt("slot");
                used[i] = item.optBoolean("exists");
                valid[i] = item.optBoolean("compatible");
                String stamp = time.format(new Date(item.optLong("timestampMs")));
                labels[i] = numbers[i] + "    " + (!used[i] ? "空" : valid[i] ? stamp : "版本不匹配");
            }
            new AlertDialog.Builder(this).setTitle(save ? "快速存档" : "快速读档")
                    .setItems(labels, (d, i) -> {
                        if (!save && !valid[i]) {
                            toast("此位置没有兼容的存档");
                        } else if (save && !used[i]) {
                            transfer(true, numbers[i]);
                        } else {
                            new AlertDialog.Builder(this)
                                    .setMessage(save ? "覆盖该快速存档？" : "读取存档并放弃当前进度？")
                                    .setNegativeButton("取消", null)
                                    .setPositiveButton("确定", (box, n) -> transfer(save, numbers[i]))
                                    .show();
                        }
                    }).show();
        } catch (JSONException e) {
            toast("无法读取快速存档列表");
        }
    }

    private void transfer(boolean save, int slot) {
        if (pending) return;
        pending = true;
        // Quick saves wait for a safe point in the VM. Never block the Android looper.
        io.execute(() -> {
            String raw = save ? GameModifierBridge.nativeQuickSave(slot)
                              : GameModifierBridge.nativeQuickLoad(slot);
            ui.post(() -> {
                pending = false;
                if (isFinishing() || isDestroyed()) return;
                try {
                    JSONObject result = new JSONObject(raw);
                    if (result.optBoolean("ok")) {
                        toast(save ? "已存档" : "已读档");
                        if (!save) skip = false;
                    } else {
                        toast(switch (result.optString("error")) {
                            case "missing_tapir_scene" -> "旧档缺少 3D 地图数据，请使用地图中断档或新版快速存档";
                            case "invalid_tapir_state" -> "3D 场景数据损坏，已取消读档";
                            case "tapir_restore_failed" -> "无法还原 3D 地图，请使用地图中断档";
                            case "movie_playing" -> "影片播放期间无法存读档";
                            default -> "操作失败  " + result.optString("error");
                        });
                    }
                } catch (JSONException e) {
                    toast("快速存读档失败");
                }
            });
        });
    }

    private void toast(String message) {
        Toast.makeText(this, message, Toast.LENGTH_SHORT).show();
    }

    @Override public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus && !mBrokenLibraries && !isFinishing()) setWindowStyle(true);
    }

    // Public signatures are called from the SDL thread by the two System 3 VMs.
    public String inputString(String value, int max) { return input.text("", value, max); }
    public String inputString(String prompt, String value, int max) { return input.text(prompt, value, max); }
    public int inputNumber(String prompt, int min, int max, int value) {
        return input.number(prompt, min, max, value);
    }
    public void midiStart(String path, int loops) { midi.start(getFilesDir(), path, loops); }
    public void midiStop() { midi.stop(); }
    public void midiPause() { midi.pause(true); }
    public void midiUnpause() { midi.pause(false); }
    public void midiSetVolume(float gain) { midi.volume(gain); }
    public void midiFadeStart(int ms, float gain, boolean stop) { midi.fade(ms, gain, stop); }
    public boolean midiIsFading() { return midi.fading(); }
    public int midiCurrentPosition() { return midi.position(); }

    @Override protected void onPause() {
        midi.background(true);
        super.onPause();
    }

    @Override protected void onResume() {
        super.onResume();
        midi.background(false);
    }

    @Override protected void onDestroy() {
        input.close();
        midi.close();
        ui.removeCallbacksAndMessages(null);
        io.shutdown();
        if (!mBrokenLibraries && mSDLThread != null && mSDLThread.isAlive()) {
            GameModifierBridge.nativeQuitGame();
            resumeNativeThread();
            nativeResume();
            // SDLActivity.join() has no timeout when Android destroys the surface.
            if (Application.getProcessName().equals(getPackageName() + ":system4")) {
                new Thread(() -> {
                    android.os.SystemClock.sleep(3000);
                    Process.killProcess(Process.myPid());
                }, "System4Shutdown").start();
            }
        }
        super.onDestroy();
        // The VM owns process-global state. Release it only in the dedicated process.
        if (Application.getProcessName().equals(getPackageName() + ":system4"))
            Process.killProcess(Process.myPid());
    }
}
