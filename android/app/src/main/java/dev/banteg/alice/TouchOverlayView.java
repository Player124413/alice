package dev.banteg.alice;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.DashPathEffect;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.Build;
import android.view.MotionEvent;
import android.view.View;

/**
 * The on-screen controls, drawn in the game's own palette.
 *
 * The view owns no game state: it forwards pointers, reads one native
 * snapshot per frame and draws it. That keeps input latency at one JNI call
 * per touch event and one small array read per frame, and it means the
 * layout, hit testing and the virtual gamepad stay identical whether the
 * overlay is edited here or restored from a profile.
 */
public final class TouchOverlayView extends View {
    private static final int MOVE = 0;
    private static final int LOOK = 1;

    private final Settings settings;
    private final float[] snapshot =
            new float[NativeBridge.SNAPSHOT_HEADER + NativeBridge.CONTROLS * NativeBridge.SNAPSHOT_STRIDE];
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint ring = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint glow = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint ui = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint uiText = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF rect = new RectF();
    private final Typeface serif = Typeface.create("serif", Typeface.BOLD);
    private final Typeface serifRegular = Typeface.create("serif", Typeface.NORMAL);

    private boolean editing;
    private int selected = -1;
    private int preset;
    private int activePointers;
    private int reportedWidth, reportedHeight;
    private float lastX, lastY, pinchDistance;
    private float opacity = 1f;
    private float density;
    // The renderer counters are on screen for the first seconds of a run, so a
    // screenshot of a broken picture carries the numbers that explain it. After
    // that they follow the stats setting like the frame time does.
    private long startedAt;
    private final String[] labels = new String[NativeBridge.CONTROLS];

    private static final int TOOLBAR_RESET = 0;
    private static final int TOOLBAR_SMALLER = 1;
    private static final int TOOLBAR_BIGGER = 2;
    private static final int TOOLBAR_FADER = 3;
    private static final int TOOLBAR_SOLID = 4;
    private static final int TOOLBAR_DONE = 5;
    private static final String[] TOOLBAR = {"Preset", "Small", "Big", "Fade", "Solid", "Done"};

    public TouchOverlayView(Context context, Settings settings) {
        super(context);
        this.settings = settings;
        density = getResources().getDisplayMetrics().density;
        fill.setStyle(Paint.Style.FILL);
        ring.setStyle(Paint.Style.STROKE);
        ring.setStrokeWidth(2f * density);
        glow.setStyle(Paint.Style.FILL);
        text.setTypeface(serif);
        text.setTextAlign(Paint.Align.CENTER);
        ui.setStyle(Paint.Style.FILL);
        uiText.setTypeface(serifRegular);
        uiText.setTextAlign(Paint.Align.CENTER);
        uiText.setColor(Color.rgb(226, 214, 190));
        setWillNotDraw(false);
    }

    /** Called by the activity once the engine thread exists. */
    public void start() {
        if (!NativeBridge.loaded()) return;
        for (int control = 0; control < labels.length; ++control) {
            String label = NativeBridge.controlLabel(control);
            labels[control] = label == null ? "" : label;
        }
        preset = settings.touchPreset();
        NativeBridge.preset(preset);
        String saved = settings.touchLayout();
        if (!saved.isEmpty()) NativeBridge.setLayout(saved);
        opacity = settings.touchOpacity();
        NativeBridge.editOpacity(opacity);
        invalidate();
    }

    public void pause() {
        NativeBridge.releaseAll();
        invalidate();
    }

    public void setSafeInsets(int left, int top, int right, int bottom) {
        if (!NativeBridge.loaded()) return;
        NativeBridge.setInsets(left, top, right, bottom);
    }

    @Override
    protected void onSizeChanged(int width, int height, int oldWidth, int oldHeight) {
        super.onSizeChanged(width, height, oldWidth, oldHeight);
        if (!NativeBridge.loaded()) return;
        NativeBridge.setScreen(width, height);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (getWidth() <= 0 || getHeight() <= 0 || !NativeBridge.loaded()) return;
        // The engine thread may have started after the first layout pass, so
        // report the drawable size until it is accepted.
        if (getWidth() != reportedWidth || getHeight() != reportedHeight) {
            NativeBridge.setScreen(getWidth(), getHeight());
            reportedWidth = getWidth();
            reportedHeight = getHeight();
        }
        int count = NativeBridge.snapshot(snapshot);
        if (count <= 0) return;
        float averageMs = snapshot[7];
        int tier = (int) snapshot[8];
        float scale = snapshot[9];
        boolean nativeEditing = snapshot[3] > 0.5f;
        if (nativeEditing && !editing) {
            editing = true;
            selected = -1;
        }
        drawControls(canvas, count);
        if (editing) drawEditor(canvas);
        if (startedAt == 0L) startedAt = android.os.SystemClock.uptimeMillis();
        boolean diagnosing = android.os.SystemClock.uptimeMillis() - startedAt < 20000L;
        if (settings.showStats() || diagnosing) {
            uiText.setTextSize(11f * density);
            uiText.setTextAlign(Paint.Align.LEFT);
            float line = getHeight() - 12f * density;
            if (averageMs > 0) {
                String stats = String.format(java.util.Locale.US,
                        "%.1f ms  %.0f fps  scale %.2f  tier %d",
                        averageMs, 1000f / averageMs, scale, tier);
                canvas.drawText(stats, 12f * density, line, uiText);
                line -= 13f * density;
            }
            String render = NativeBridge.renderStats();
            if (render != null && !render.isEmpty()) {
                canvas.drawText(render, 12f * density, line, uiText);
            }
            uiText.setTextAlign(Paint.Align.CENTER);
        }
    }

    private void drawControls(Canvas canvas, int count) {
        int controls = (int) snapshot[0];
        float width = snapshot[1], height = snapshot[2];
        if (controls <= 0 || width <= 0 || height <= 0) return;
        if (controls > NativeBridge.CONTROLS) controls = NativeBridge.CONTROLS;
        for (int control = 0; control < controls; ++control) {
            int base = NativeBridge.SNAPSHOT_HEADER + control * NativeBridge.SNAPSHOT_STRIDE;
            float cx = snapshot[base], cy = snapshot[base + 1], radius = snapshot[base + 2];
            float alpha = snapshot[base + 3];
            boolean pressed = snapshot[base + 4] > 0.5f;
            boolean chosen = snapshot[base + 5] > 0.5f;
            float axisX = snapshot[base + 6], axisY = snapshot[base + 7];
            if (radius < 2) continue;
            boolean stick = control == MOVE || control == LOOK;
            int glowAlpha = (int) (Math.min(1f, Math.max(0f, (pressed ? 0.34f : 0.16f) * alpha) * 255));
            glow.setColor(Color.argb(glowAlpha, 214, 198, 158));
            canvas.drawCircle(cx, cy, radius, glow);
            ring.setColor(Color.argb((int) (0.85f * alpha * 255), 236, 224, 194));
            ring.setStrokeWidth((pressed ? 3.2f : 2.2f) * density);
            canvas.drawCircle(cx, cy, radius, ring);
            ring.setColor(Color.argb((int) (0.35f * alpha * 255), 120, 96, 72));
            ring.setStrokeWidth(1.2f * density);
            canvas.drawCircle(cx, cy, radius * 0.72f, ring);
            if (stick) {
                float knobX = cx + axisX * radius * 0.72f;
                float knobY = cy + axisY * radius * 0.72f;
                fill.setColor(Color.argb((int) ((pressed ? 0.55f : 0.30f) * alpha * 255), 240, 232, 208));
                canvas.drawCircle(knobX, knobY, radius * 0.30f, fill);
                fill.setColor(Color.argb((int) (0.12f * alpha * 255), 24, 18, 14));
                canvas.drawCircle(cx, cy, radius * 0.90f, fill);
                ring.setColor(Color.argb((int) (0.5f * alpha * 255), 236, 224, 194));
                ring.setStrokeWidth(2f * density);
                canvas.drawCircle(cx, cy, radius * 0.90f, ring);
            } else {
                text.setColor(Color.argb((int) (alpha * 255), 240, 230, 206));
                text.setTextSize(Math.max(9f * density, radius * 0.62f));
                String label = control < labels.length ? labels[control] : "";
                canvas.drawText(label, cx, cy + radius * 0.22f, text);
            }
            if (chosen && editing) {
                ring.setColor(Color.rgb(232, 176, 96));
                ring.setStrokeWidth(2.5f * density);
                ring.setPathEffect(new DashPathEffect(new float[]{6 * density, 5 * density}, 0));
                canvas.drawCircle(cx, cy, radius * 1.18f, ring);
                ring.setPathEffect(null);
            }
        }
    }

    private void drawEditor(Canvas canvas) {
        float width = getWidth(), height = getHeight();
        ui.setColor(Color.argb(120, 8, 6, 5));
        rect.set(0, 0, width, 30 * density);
        canvas.drawRect(rect, ui);
        uiText.setTextSize(12f * density);
        uiText.setTextAlign(Paint.Align.LEFT);
        canvas.drawText("Drag a control, pinch to resize. Layout saves with the profile.",
                10 * density, 20 * density, uiText);
        uiText.setTextAlign(Paint.Align.CENTER);

        float buttonWidth = width / TOOLBAR.length;
        float top = height - 46 * density;
        ui.setColor(Color.argb(150, 8, 6, 5));
        rect.set(0, top, width, height);
        canvas.drawRect(rect, ui);
        for (int i = 0; i < TOOLBAR.length; ++i) {
            float left = i * buttonWidth;
            boolean active = i == TOOLBAR_DONE;
            ui.setColor(active ? Color.argb(210, 92, 66, 40) : Color.argb(120, 30, 22, 16));
            rect.set(left + 2 * density, top + 4 * density,
                    left + buttonWidth - 2 * density, height - 4 * density);
            canvas.drawRect(rect, ui);
            uiText.setTextSize(11f * density);
            uiText.setColor(Color.rgb(230, 216, 190));
            canvas.drawText(TOOLBAR[i], left + buttonWidth / 2f, top + 25 * density, uiText);
        }
        uiText.setColor(Color.rgb(226, 214, 190));
        if (selected >= 0 && selected < labels.length) {
            uiText.setTextSize(13f * density);
            canvas.drawText("Selected: " + labels[selected], width / 2f, 52 * density, uiText);
        }
    }

    private int toolbarAt(float x, float y) {
        float width = getWidth(), height = getHeight();
        float top = height - 46 * density;
        if (y < top) return -1;
        int index = (int) (x / (width / TOOLBAR.length));
        return index < 0 || index >= TOOLBAR.length ? -1 : index;
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (!NativeBridge.loaded()) return false;
        int action = event.getActionMasked();
        if (editing) return editorTouch(event, action);
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN:
            case MotionEvent.ACTION_MOVE:
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: {
                int index = event.getActionIndex();
                int pointerId = event.getPointerId(index);
                for (int i = 0; i < event.getPointerCount(); ++i) {
                    float x = event.getX(i), y = event.getY(i);
                    int id = event.getPointerId(i);
                    int state = NativeBridge.MOVE;
                    if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
                        if (id == pointerId) state = NativeBridge.DOWN;
                    } else if (action == MotionEvent.ACTION_UP) {
                        state = NativeBridge.UP;
                    } else if (action == MotionEvent.ACTION_POINTER_UP && id == pointerId) {
                        state = NativeBridge.UP;
                    }
                    NativeBridge.pointer(state, id, x, y);
                }
                if (action == MotionEvent.ACTION_CANCEL) NativeBridge.releaseAll();
                // Three fingers down together opens the layout editor; it is
                // deliberate, so it cannot happen while playing.
                if (action == MotionEvent.ACTION_POINTER_DOWN && event.getPointerCount() == 3) {
                    NativeBridge.releaseAll();
                    beginEditing();
                }
                invalidate();
                return true;
            }
            case MotionEvent.ACTION_CANCEL:
                NativeBridge.releaseAll();
                invalidate();
                return true;
            default:
                return true;
        }
    }

    private boolean editorTouch(MotionEvent event, int action) {
        switch (action) {
            case MotionEvent.ACTION_DOWN: {
                float x = event.getX(), y = event.getY();
                int button = toolbarAt(x, y);
                if (button >= 0) {
                    runToolbar(button);
                    return true;
                }
                NativeBridge.editPick(x, y);
                selected = NativeBridge.selected();
                lastX = x;
                lastY = y;
                activePointers = 1;
                pinchDistance = 0;
                invalidate();
                return true;
            }
            case MotionEvent.ACTION_POINTER_DOWN: {
                if (event.getPointerCount() == 2) {
                    pinchDistance = distance(event);
                    activePointers = 2;
                }
                return true;
            }
            case MotionEvent.ACTION_MOVE: {
                if (activePointers >= 2) {
                    float now = distance(event);
                    if (pinchDistance > 4 && now > 4) {
                        float factor = now / pinchDistance;
                        if (factor > 1.08f || factor < 0.92f) {
                            NativeBridge.editScale(factor);
                            pinchDistance = now;
                            invalidate();
                        }
                    }
                    return true;
                }
                float x = event.getX(), y = event.getY();
                NativeBridge.editDrag(x - lastX, y - lastY);
                lastX = x;
                lastY = y;
                invalidate();
                return true;
            }
            case MotionEvent.ACTION_POINTER_UP:
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                activePointers = 0;
                pinchDistance = 0;
                invalidate();
                return true;
            default:
                return true;
        }
    }

    private float distance(MotionEvent event) {
        if (event.getPointerCount() < 2) return 0;
        float dx = event.getX(0) - event.getX(1);
        float dy = event.getY(0) - event.getY(1);
        return (float) Math.hypot(dx, dy);
    }

    private void runToolbar(int button) {
        switch (button) {
            case TOOLBAR_RESET: {
                preset = (preset + 1) % Settings.TOUCH_PRESETS.length;
                settings.setTouchPreset(preset);
                settings.setTouchLayout("");
                NativeBridge.preset(preset);
                NativeBridge.editPick(0, 0);
                selected = NativeBridge.selected();
                break;
            }
            case TOOLBAR_SMALLER:
                NativeBridge.editScale(0.92f);
                break;
            case TOOLBAR_BIGGER:
                NativeBridge.editScale(1.08f);
                break;
            case TOOLBAR_FADER:
                NativeBridge.editOpacity(Math.max(0.3f, opacity - 0.1f));
                opacity = Math.max(0.3f, opacity - 0.1f);
                break;
            case TOOLBAR_SOLID:
                NativeBridge.editOpacity(Math.min(1f, opacity + 0.1f));
                opacity = Math.min(1f, opacity + 0.1f);
                break;
            case TOOLBAR_DONE:
                NativeBridge.editEnd();
                editing = false;
                String layout = NativeBridge.layout();
                if (layout != null) settings.setTouchLayout(layout);
                settings.setTouchOpacity(opacity);
                invalidate();
                return;
            default:
                break;
        }
        invalidate();
    }

    /** Opens the editor; also used by the launcher's "edit in game" button. */
    public void beginEditing() {
        editing = true;
        NativeBridge.editBegin();
        invalidate();
    }

    @Override
    public void onWindowFocusChanged(boolean hasWindowFocus) {
        super.onWindowFocusChanged(hasWindowFocus);
        if (!hasWindowFocus) {
            NativeBridge.releaseAll();
            invalidate();
        }
    }

    /** Ask Android for a stable drawable size; useful for cutouts on API 28+. */
    public void applyInsets(View root) {
        if (Build.VERSION.SDK_INT >= 28) {
            root.setOnApplyWindowInsetsListener((view, insets) -> {
                if (Build.VERSION.SDK_INT >= 30) {
                    android.graphics.Insets bars = insets.getInsets(
                            android.view.WindowInsets.Type.systemBars()
                                    | android.view.WindowInsets.Type.displayCutout());
                    setSafeInsets(bars.left, bars.top, bars.right, bars.bottom);
                } else {
                    setSafeInsets(insets.getSystemWindowInsetLeft(), insets.getSystemWindowInsetTop(),
                            insets.getSystemWindowInsetRight(), insets.getSystemWindowInsetBottom());
                }
                return insets;
            });
        }
    }
}
