package dev.ocha;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Application;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.os.ResultReceiver;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.window.OnBackInvokedDispatcher;
import java.io.File;
import java.io.IOException;
import org.rlvm.android.NativeBridge;

/** The VM owns global audio state and HOME. Keep each run in its own private process. */
public final class RealLiveActivity extends Activity {
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final NativeBridge vm = new NativeBridge();
    private GameView game;
    private enum Phase { IDLE, RUNNING, STOPPING }
    private Phase phase = Phase.IDLE;
    private AlertDialog menu;

    static void registerPlayers(PlayerRegistry players) {
        players.register("reallive", (context, game, engine, entry, frame) ->
                launch(context, game, entry, frame));
    }

    static Intent launch(Context context, String id, String entry, ResultReceiver frame)
            throws IOException {
        GameFiles files = new GameFiles(context, id, entry);
        File boot = files.entry;
        if (!boot.getName().equalsIgnoreCase("seen.txt"))
            throw new IOException("RealLive 启动文件无效");
        File[] settings = boot.getParentFile().listFiles(f -> f.getName().equalsIgnoreCase("gameexe.ini"));
        if (settings == null || settings.length != 1 || !settings[0].isFile()
                || !settings[0].equals(settings[0].getCanonicalFile()))
            throw new IOException("需要同目录下的 Gameexe.ini");
        File saves = files.saves("reallive");
        return new Intent(context, RealLiveActivity.class).putExtra("folder", boot.getParent())
                .putExtra("save", saves.getPath()).putExtra("frame", frame);
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        try {
            System.loadLibrary("c++_shared");
            System.loadLibrary("rlvm");
            vm.setDiagnosticsDir(getIntent().getStringExtra("save"));
        } catch (LinkageError e) {
            fail("无法加载 RealLive 运行库");
            return;
        }
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().setDecorFitsSystemWindows(false);
        game = new GameView();
        phase = Phase.RUNNING;
        setContentView(game);
        getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::showMenu);
        String folder = getIntent().getStringExtra("folder");
        new Thread(() -> {
            String report = vm.runScenario(folder, Integer.MAX_VALUE);
            ui.post(() -> complete(report));
        }, "RealLive").start();
    }

    private void complete(String report) {
        if (isFinishing() || isDestroyed()) return;
        boolean stopped = phase == Phase.STOPPING;
        phase = Phase.IDLE;
        game.refresh();
        if (report == null || !report.contains("RUN OK") ||
                (!stopped && (game.image == null || !report.contains("halted = yes")))) {
            fail("RealLive 运行中断，请检查起始场景、游戏资源和容器中的 reallive/rlvm-log.txt");
            return;
        }
        setResult(RESULT_OK);
        finish();
    }

    private void fail(String reason) {
        setResult(RESULT_CANCELED, new Intent().putExtra("error", reason));
        finish();
    }

    @Override public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus) {
            WindowInsetsController bar = getWindow().getInsetsController();
            bar.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            bar.hide(WindowInsets.Type.systemBars());
        }
    }

    private void stop() {
        if (phase != Phase.RUNNING) return;
        phase = Phase.STOPPING;
        vm.setEngineSuspended(false);
        vm.requestStop();
        ui.postDelayed(() -> {
            if (phase == Phase.STOPPING) fail("RealLive 未能及时退出，请检查最近的存档");
        }, 8000);
    }

    private void showMenu() {
        if (phase != Phase.RUNNING || (menu != null && menu.isShowing())) return;
        String[] items = {"继续游戏", "右键菜单", "向上滚动", "向下滚动", "退出游戏"};
        menu = new AlertDialog.Builder(this).setTitle("RealLive").setItems(items, (dialog, i) -> {
            switch (i) {
                case 1 -> game.rightClick();
                case 2 -> vm.wheelEvent(1);
                case 3 -> vm.wheelEvent(-1);
                case 4 -> stop();
            }
        }).show();
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        int key = switch (event.getKeyCode()) {
            case KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_BUTTON_A -> 13;
            case KeyEvent.KEYCODE_ESCAPE, KeyEvent.KEYCODE_BUTTON_B -> 27;
            case KeyEvent.KEYCODE_SPACE -> 32;
            case KeyEvent.KEYCODE_DPAD_UP -> 273;
            case KeyEvent.KEYCODE_DPAD_DOWN -> 274;
            case KeyEvent.KEYCODE_DPAD_RIGHT -> 275;
            case KeyEvent.KEYCODE_DPAD_LEFT -> 276;
            case KeyEvent.KEYCODE_SHIFT_LEFT, KeyEvent.KEYCODE_SHIFT_RIGHT -> 304;
            case KeyEvent.KEYCODE_CTRL_LEFT, KeyEvent.KEYCODE_CTRL_RIGHT -> 306;
            default -> 0;
        };
        if (phase != Phase.RUNNING || key == 0) return super.dispatchKeyEvent(event);
        if (event.getRepeatCount() == 0) vm.keyEvent(key, event.getAction() == KeyEvent.ACTION_DOWN);
        return true;
    }

    @Override protected void onPause() {
        if (phase == Phase.RUNNING) vm.setEngineSuspended(true);
        super.onPause();
    }

    @Override protected void onResume() {
        super.onResume();
        if (phase == Phase.RUNNING) vm.setEngineSuspended(false);
    }

    @Override protected void onDestroy() {
        ui.removeCallbacksAndMessages(null);
        if (phase == Phase.RUNNING) vm.requestStop();
        super.onDestroy();
        if (Application.getProcessName().equals(getPackageName() + ":reallive"))
            Process.killProcess(Process.myPid());
    }

    private final class GameView extends View {
        private final RealLiveFrame frame = new RealLiveFrame();
        private final RectF target = new RectF();
        private final Paint paint = new Paint(Paint.FILTER_BITMAP_FLAG);
        private Bitmap image;
        private float x, y;
        private int button;

        GameView() { super(RealLiveActivity.this); }

        void refresh() {
            if (!frame.update(vm)) return;
            boolean first = image == null;
            if (first || image.getWidth() != frame.width || image.getHeight() != frame.height) {
                image = Bitmap.createBitmap(frame.width, frame.height, Bitmap.Config.ARGB_8888);
                image.setHasAlpha(false);
                x = frame.width * .5f;
                y = frame.height * .5f;
            }
            image.copyPixelsFromBuffer(frame.pixels);
            if (first) {
                ResultReceiver receiver = getIntent().getParcelableExtra("frame", ResultReceiver.class);
                if (receiver != null) receiver.send(RESULT_OK, null);
            }
        }

        @Override protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            refresh();
            canvas.drawColor(Color.BLACK);
            if (image != null) {
                float scale = Math.min((float) getWidth() / image.getWidth(),
                        (float) getHeight() / image.getHeight());
                float dx = (getWidth() - image.getWidth() * scale) * .5f;
                float dy = (getHeight() - image.getHeight() * scale) * .5f;
                target.set(dx, dy, getWidth() - dx, getHeight() - dy);
                canvas.drawBitmap(image, null, target, paint);
            }
            if (phase != Phase.IDLE) postInvalidateOnAnimation();
        }

        void rightClick() {
            vm.touchEvent(0, x, y, 2);
            vm.touchEvent(2, x, y, 2);
        }

        @Override public boolean onGenericMotionEvent(MotionEvent e) {
            if (e.getActionMasked() == MotionEvent.ACTION_SCROLL) {
                vm.wheelEvent(e.getAxisValue(MotionEvent.AXIS_VSCROLL) > 0 ? 1 : -1);
                return true;
            }
            return super.onGenericMotionEvent(e);
        }

        @Override public boolean onTouchEvent(MotionEvent e) {
            int action = e.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN) {
                if (!target.contains(e.getX(), e.getY())) {
                    showMenu();
                    return true;
                }
                button = (e.getButtonState() & MotionEvent.BUTTON_SECONDARY) != 0 ? 2 : 1;
            }
            if (button == 0 || image == null) return true;
            x = Math.max(0f, Math.min(image.getWidth() - 1f,
                    (e.getX() - target.left) * image.getWidth() / target.width()));
            y = Math.max(0f, Math.min(image.getHeight() - 1f,
                    (e.getY() - target.top) * image.getHeight() / target.height()));
            switch (action) {
                case MotionEvent.ACTION_DOWN -> vm.touchEvent(0, x, y, button);
                case MotionEvent.ACTION_MOVE -> vm.touchEvent(1, x, y, button);
                case MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    int released = e.getEventTime() - e.getDownTime() >= 550 ? 2 : button;
                    vm.touchEvent(2, x, y, released);
                    button = 0;
                }
            }
            return true;
        }
    }
}
