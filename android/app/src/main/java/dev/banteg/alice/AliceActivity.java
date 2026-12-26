package dev.banteg.alice;

import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.view.WindowManager;
import android.widget.Toast;
import android.widget.FrameLayout;

import org.libsdl.app.SDLActivity;

import java.util.ArrayList;
import java.util.List;

/**
 * The game window. SDLActivity owns the surface, the audio device, the
 * controller subsystem and the native thread; this class adds the launcher's
 * arguments and the on-screen controls above the surface.
 *
 * The engine runs exactly the command line it would on a desktop, so every
 * cvar, save slot, language and campaign behaviour stays the same. The only
 * Android-specific switch is --library-dir, which tells the host where the APK
 * placed libgame.so and libclient.so.
 */
public class AliceActivity extends SDLActivity {
    private TouchOverlayView overlay;
    private Settings settings;
    private boolean overlayStarted;

    @Override
    protected String[] getLibraries() {
        // SDLActivity dlopens the last entry and looks for SDL_main there, so
        // SDL has to come first: its JNI glue (JNI_OnLoad, nativeRunMain,
        // touch and sensor callbacks) lives in libSDL3.so, and libalice.so
        // links against it and exports SDL_main itself.
        return new String[]{"SDL3", "alice"};
    }

    @Override
    protected String[] getArguments() {
        settings = new Settings(this);
        Intent intent = getIntent();
        String data = intent.getStringExtra("data");
        String profile = intent.getStringExtra("profile");
        String language = intent.getStringExtra("language");
        if (language == null) language = settings.language();
        int quality = intent.getIntExtra("quality", settings.quality());
        int fps = intent.getIntExtra("fps", Settings.FPS_TARGETS[settings.fpsTarget()]);
        float scale = intent.getFloatExtra("scale", settings.renderScale());
        boolean stats = intent.getBooleanExtra("stats", settings.showStats());

        List<String> args = new ArrayList<>();
        args.add("--library-dir");
        args.add(getApplicationInfo().nativeLibraryDir);
        if (data != null && !data.isEmpty()) {
            args.add("--data");
            args.add(data);
        }
        if (profile != null && !profile.isEmpty()) {
            args.add("--profile");
            args.add(profile);
        }
        args.add("--language");
        args.add(language);
        // The port's own frame limiter holds the target refresh rate. A phone
        // that cannot reach it falls back automatically through the tier
        // governor instead of dropping frames unevenly.
        if (fps > 0) {
            args.add("+set");
            args.add("com_maxfps");
            args.add(Integer.toString(fps));
        } else {
            args.add("+set");
            args.add("com_maxfps");
            args.add("0");
        }
        args.add("+set");
        args.add("r_mobileQuality");
        args.add(Integer.toString(quality));
        if (scale > 0) {
            args.add("+set");
            args.add("r_renderScale");
            args.add(String.format(java.util.Locale.US, "%.2f", scale));
        }
        args.add("+set");
        args.add("r_mobileStats");
        args.add(stats ? "1" : "0");
        // Presentation is always a full-surface swap; vsync keeps tearing off
        // and pairs with the limiter above.
        args.add("+set");
        args.add("r_swapInterval");
        args.add("1");
        return args.toArray(new String[0]);
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        CrashLog.install(this);
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        settings = new Settings(this);
        FrameLayout root = findViewById(android.R.id.content);
        overlay = new TouchOverlayView(this, settings);
        root.addView(overlay, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        overlay.applyInsets(root);
        applyImmersiveMode();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (!NativeBridge.loaded()) {
            // Return to the launcher, which shows the recorded reason, instead
            // of throwing UnsatisfiedLinkError out of a lifecycle callback.
            CrashLog.record(this, "Native library failed to load\n" + NativeBridge.loadError());
            Toast.makeText(this, "Native library failed to load", Toast.LENGTH_LONG).show();
            finish();
            return;
        }
        applyImmersiveMode();
        if (overlay != null) {
            if (!overlayStarted) {
                overlay.start();
                overlayStarted = true;
            }
            overlay.setVisibility(View.VISIBLE);
        }
    }

    @Override
    protected void onPause() {
        if (overlay != null) overlay.pause();
        super.onPause();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) applyImmersiveMode();
    }

    @SuppressWarnings("deprecation")
    private void applyImmersiveMode() {
        View decor = getWindow().getDecorView();
        if (Build.VERSION.SDK_INT >= 30) {
            android.view.WindowInsetsController controller = getWindow().getInsetsController();
            if (controller != null) {
                controller.hide(android.view.WindowInsets.Type.systemBars());
                controller.setSystemBarsBehavior(
                        android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else {
            decor.setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    | View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        }
    }
}
