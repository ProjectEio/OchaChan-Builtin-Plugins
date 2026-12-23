package io.github.kichikuou.xsystem4;

/** JNI name exported by libxsystem4. Counts actual GPU presentations. */
public final class DeveloperDebugHud {
    private DeveloperDebugHud() {}
    public static native long nativeGetRenderedFrameCount();
}
