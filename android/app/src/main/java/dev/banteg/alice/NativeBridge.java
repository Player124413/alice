package dev.banteg.alice;

/**
 * Thin JNI surface. Every function here is a handful of coordinates or a
 * short string; the layout model, gesture rules and the virtual gamepad all
 * live in native code so the engine sees one consistent input source.
 */
public final class NativeBridge {
    private NativeBridge() {}

    /** Pointer actions, matching touch.h. */
    public static final int DOWN = 0;
    public static final int MOVE = 1;
    public static final int UP = 2;
    public static final int CANCEL_ALL = 3;

    public static final int SNAPSHOT_HEADER = 10;
    public static final int SNAPSHOT_STRIDE = 8;
    public static final int CONTROLS = 12;

    public static native void setScreen(int width, int height);

    public static native void setInsets(int left, int top, int right, int bottom);

    public static native void pointer(int action, int id, float x, float y);

    public static native void releaseAll();

    public static native int snapshot(float[] values);

    public static native String layout();

    public static native boolean setLayout(String text);

    public static native void preset(int preset);

    public static native void editBegin();

    public static native boolean editPick(float x, float y);

    public static native boolean editDrag(float dx, float dy);

    public static native boolean editScale(float factor);

    public static native boolean editOpacity(float opacity);

    public static native boolean editReset();

    public static native void editEnd();

    public static native int selected();

    public static native String controlLabel(int control);

    public static native float renderScale();

    public static native int qualityTier();
}
