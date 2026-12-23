package dev.ocha;

import android.os.Bundle;
import android.os.ResultReceiver;
import java.io.File;
import org.godotengine.godot.Godot;
import org.godotengine.godot.GodotActivity;

/** Runs in :godot so engine globals cannot outlive the game session. */
public final class GodotGameActivity extends GodotActivity {
    private File saves;

    @Override public void onCreate(Bundle state) {
        saves = new File(getIntent().getStringExtra("save"));
        super.onCreate(state);
    }

    @Override public File getFilesDir() {
        return saves == null ? super.getFilesDir() : saves;
    }

    @Override public void onGodotMainLoopStarted() {
        runOnUiThread(() -> {
            setResult(RESULT_OK);
            ResultReceiver receiver = getIntent().getParcelableExtra("frame", ResultReceiver.class);
            if (receiver != null) receiver.send(1, null);
        });
    }

    @Override public int onNewGodotInstanceRequested(String[] args) { return -1; }

    @Override public void onGodotForceQuit(Godot instance) {
        runOnUiThread(this::finish);
    }

    @Override public void onDestroy() {
        super.onDestroy();
        if (isFinishing()) android.os.Process.killProcess(android.os.Process.myPid());
    }
}
