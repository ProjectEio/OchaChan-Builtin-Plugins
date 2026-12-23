package dev.ocha;

import android.media.AudioAttributes;
import android.media.MediaPlayer;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;
import java.io.File;
import java.io.IOException;

/** xsystem35 emits one MIDI stream to SDL's private temporary file. */
final class AliceMidi {
    private final Handler timer = new Handler(Looper.getMainLooper());
    private MediaPlayer player;
    private boolean paused, background, closed, fading;
    private float gain = 1f;
    private int repeats, generation;

    synchronized void start(File files, String path, int loops) {
        if (closed || path == null) return;
        stop();
        try {
            File track = new File(files, "tmp.mid").getCanonicalFile();
            if (!track.equals(new File(path).getCanonicalFile()) ||
                    !track.getParentFile().equals(files.getCanonicalFile()) || !track.isFile()) return;
            MediaPlayer mp = new MediaPlayer();
            player = mp;
            mp.setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                    .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build());
            mp.setDataSource(track.getPath());
            mp.prepare();
            mp.setLooping(loops <= 0);
            mp.setVolume(gain, gain);
            repeats = loops > 1 ? loops - 1 : 0;
            mp.setOnCompletionListener(this::complete);
            mp.setOnErrorListener((source, what, extra) -> {
                synchronized (this) {
                    if (player == source) stop();
                }
                return true;
            });
            paused = false;
            sync();
        } catch (IOException | RuntimeException e) {
            stop();
            Log.w("Ocha", "Cannot play MIDI", e);
        }
    }

    private synchronized void complete(MediaPlayer mp) {
        if (mp != player) return;
        if (repeats <= 0) {
            stop();
        } else {
            --repeats;
            mp.seekTo(0);
            sync();
        }
    }

    private void sync() {
        if (player == null) return;
        if (paused || background) {
            if (player.isPlaying()) player.pause();
        } else if (!player.isPlaying()) {
            player.start();
        }
    }

    synchronized void pause(boolean value) { paused = value; sync(); }
    synchronized void background(boolean value) { background = value; sync(); }
    synchronized int position() { return player == null ? -1 : player.getCurrentPosition(); }
    synchronized boolean fading() { return fading; }

    private void setGain(float value) {
        gain = Math.max(0f, Math.min(1f, value));
        if (player != null) player.setVolume(gain, gain);
    }

    private void cancelFade() {
        ++generation;
        fading = false;
        timer.removeCallbacksAndMessages(null);
    }

    synchronized void volume(float value) {
        cancelFade();
        setGain(value);
    }

    synchronized void fade(int ms, float value, boolean stopAfter) {
        cancelFade();
        if (player == null || ms <= 0) {
            setGain(value);
            if (stopAfter) stop();
            return;
        }
        int id = generation;
        long start = SystemClock.uptimeMillis();
        float from = gain;
        fading = true;
        timer.post(new Runnable() {
            @Override public void run() {
                synchronized (AliceMidi.this) {
                    if (id != generation) return;
                    float t = Math.min(1f, (SystemClock.uptimeMillis() - start) / (float) ms);
                    setGain(from + (value - from) * t);
                    if (t < 1f) timer.postDelayed(this, 16);
                    else {
                        fading = false;
                        if (stopAfter) stop();
                    }
                }
            }
        });
    }

    synchronized void stop() {
        cancelFade();
        if (player != null) player.release();
        player = null;
    }

    synchronized void close() {
        closed = true;
        stop();
    }
}
