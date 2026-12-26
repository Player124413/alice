package dev.banteg.alice;

/**
 * Thin JNI surface. Every function here is a handful of coordinates or a
 * short string; the layout model, gesture rules and the virtual gamepad all
 * live in native code so the engine sees one consistent input source.
 */
public final class NativeBridge {
    private NativeBridge() {}

    /**
     * Loading the libraries here, not only through SDLActivity, keeps the
     * failure in one place with a message we can show: when the native half is
     * missing, every JNI call would otherwise throw UnsatisfiedLinkError from
     * a paint or resume callback, which reads as a crash with no explanation.
     * SDL has to come first, because libalice.so links against it.
     */
    private static final String LOAD_ERROR = load();

    private static String load() {
        try {
            System.loadLibrary("SDL3");
            System.loadLibrary("alice");
            // A loaded library is not enough: the JNI entry points have to be
            // exported too. One label lookup proves the table resolves before
            // the overlay starts calling into it from onDraw and onResume.
            controlLabel(0);
            return "";
        } catch (UnsatisfiedLinkError error) {
            return error.getMessage() == null ? error.toString() : error.getMessage();
        }
    }

    /** Empty when the native half is usable. */
    static String loadError() {
        return LOAD_ERROR;
    }

    static boolean loaded() {
        return LOAD_ERROR.isEmpty();
    }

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

    /** Renderer counters for the diagnostics line: draws, vertices, GL error. */
    public static native String renderStats();

    public static native float renderScale();

    public static native int qualityTier();
}
