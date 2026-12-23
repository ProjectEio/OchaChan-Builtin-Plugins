package io.github.kichikuou.xsystem4;

/** Only the session controls used by Ocha's System 4 menu. */
public final class GameModifierBridge {
    private GameModifierBridge() {}
    public static native String nativeQuickSave(int slot);
    public static native String nativeQuickLoad(int slot);
    public static native String nativeQuickSaveListJson();
    public static native void nativeQuitGame();
    public static native void nativeSetCtrlSkip(boolean enabled);
    public static native void nativeSetGameSpeed(int speedPct);
}
