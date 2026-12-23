package dev.ocha;

import android.app.Activity;
import android.app.AlertDialog;
import android.os.Looper;
import android.text.InputFilter;
import android.text.InputType;
import android.widget.EditText;
import java.util.concurrent.CompletableFuture;
import java.util.function.Predicate;

/** The SDL thread waits for a reply. Closing the activity must unblock it before SDL joins. */
final class AliceInput {
    private final Activity activity;
    private CompletableFuture<String> pending;
    private boolean closed;

    AliceInput(Activity activity) { this.activity = activity; }

    String text(String title, String value, int limit) {
        return ask(title, value, limit, InputType.TYPE_CLASS_TEXT, s -> true);
    }

    int number(String title, int min, int max, int value) {
        int lo = Math.min(min, max), hi = Math.max(min, max);
        String answer = ask(title, Integer.toString(Math.max(lo, Math.min(hi, value))), 11,
                InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_SIGNED, s -> {
                    try {
                        int n = Integer.parseInt(s);
                        return n >= lo && n <= hi;
                    } catch (NumberFormatException e) {
                        return false;
                    }
                });
        return answer == null ? -1 : Integer.parseInt(answer);
    }

    private String ask(String title, String value, int limit, int type, Predicate<String> valid) {
        if (Looper.myLooper() == Looper.getMainLooper()) return null;
        CompletableFuture<String> result = new CompletableFuture<>();
        synchronized (this) {
            if (closed || pending != null) return null;
            pending = result;
        }
        activity.runOnUiThread(() -> {
            if (result.isDone() || activity.isFinishing() || activity.isDestroyed()) {
                result.complete(null);
                return;
            }
            EditText field = new EditText(activity);
            field.setInputType(type);
            if (limit > 0) field.setFilters(new InputFilter[]{new InputFilter.LengthFilter(limit)});
            field.setText(value);
            field.selectAll();
            AlertDialog dialog = new AlertDialog.Builder(activity).setTitle(title).setView(field)
                    .setPositiveButton(android.R.string.ok, null)
                    .setNegativeButton(android.R.string.cancel, null)
                    .setOnDismissListener(d -> result.complete(null)).create();
            dialog.show();
            dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
                String answer = field.getText().toString();
                if (!valid.test(answer)) {
                    field.setError("请输入允许范围内的数字");
                    return;
                }
                result.complete(answer);
                dialog.dismiss();
            });
        });
        try {
            return result.join();
        } finally {
            synchronized (this) { pending = null; }
        }
    }

    synchronized void close() {
        closed = true;
        if (pending != null) pending.complete(null);
    }
}
