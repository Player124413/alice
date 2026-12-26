package dev.banteg.alice;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Bundle;

import java.io.File;

/**
 * Player choices the launcher owns. The engine archives its own cvars in the
 * profile; this file only holds what has to exist before the engine starts and
 * what the overlay needs while it runs.
 */
public final class Settings {
    public static final int QUALITY_PERFORMANCE = 0;
    public static final int QUALITY_BALANCED = 1;
    public static final int QUALITY_QUALITY = 2;
    public static final int QUALITY_CUSTOM = 3;

    public static final String[] QUALITY_NAMES = {"Performance", "Balanced", "Quality", "Custom"};
    public static final String[] TOUCH_PRESETS = {"Classic", "Compact", "Thumb", "Lefty"};
    public static final String[] LANGUAGES = {"en", "de", "fr", "es"};
    public static final String[] LANGUAGE_NAMES = {"English", "Deutsch", "Français", "Español"};
    public static final int[] FPS_TARGETS = {60, 90, 120, 0};
    public static final String[] FPS_NAMES = {"60 fps", "90 fps", "120 fps", "Unlimited"};

    private final SharedPreferences prefs;

    public Settings(Context context) {
        prefs = context.getSharedPreferences("alice", Context.MODE_PRIVATE);
    }

    public int quality() {
        return prefs.getInt("quality", QUALITY_BALANCED);
    }

    public void setQuality(int value) {
        prefs.edit().putInt("quality", value).apply();
    }

    public float renderScale() {
        return prefs.getFloat("renderScale", 0f);
    }

    public void setRenderScale(float value) {
        prefs.edit().putFloat("renderScale", value).apply();
    }

    public int fpsTarget() {
        int index = prefs.getInt("fps", 0);
        return index >= 0 && index < FPS_TARGETS.length ? index : 0;
    }

    public void setFpsTarget(int index) {
        prefs.edit().putInt("fps", index).apply();
    }

    public String language() {
        String value = prefs.getString("language", "en");
        return value == null ? "en" : value;
    }

    public void setLanguage(String value) {
        prefs.edit().putString("language", value).apply();
    }

    public int touchPreset() {
        return prefs.getInt("touchPreset", 0);
    }

    public void setTouchPreset(int value) {
        prefs.edit().putInt("touchPreset", value).apply();
    }

    public float touchOpacity() {
        return prefs.getFloat("touchOpacity", 1f);
    }

    public void setTouchOpacity(float value) {
        prefs.edit().putFloat("touchOpacity", value).apply();
    }

    /** Layout text saved from the in-game editor; empty means "use the preset". */
    public String touchLayout() {
        String value = prefs.getString("touchLayout", "");
        return value == null ? "" : value;
    }

    public void setTouchLayout(String value) {
        prefs.edit().putString("touchLayout", value).apply();
    }

    public boolean showStats() {
        return prefs.getBoolean("stats", false);
    }

    public void setShowStats(boolean value) {
        prefs.edit().putBoolean("stats", value).apply();
    }

    public String gameDataDir(Context context) {
        String value = prefs.getString("dataDir", "");
        if (value != null && !value.isEmpty()) return value;
        return GameData.defaultDataDir(context).getAbsolutePath();
    }

    public void setGameDataDir(String value) {
        prefs.edit().putString("dataDir", value).apply();
    }

    public String profileDir(Context context) {
        return GameData.defaultProfileDir(context).getAbsolutePath();
    }

    /** Extra engine commands from the launcher, one per "+set" pair. */
    public Bundle engineArguments(Context context) {
        Bundle bundle = new Bundle();
        // The engine wants the directory that holds base/, which is not always
        // the imported one: a picked base or bin folder is copied one level down.
        String data = GameData.root(new File(gameDataDir(context))).getAbsolutePath();
        String profile = profileDir(context);
        int fps = FPS_TARGETS[fpsTarget()];
        bundle.putString("data", data);
        bundle.putString("profile", profile);
        bundle.putString("language", language());
        bundle.putInt("quality", quality());
        bundle.putInt("fps", fps);
        bundle.putBoolean("stats", showStats());
        bundle.putInt("touchPreset", touchPreset());
        bundle.putFloat("touchOpacity", touchOpacity());
        bundle.putString("touchLayout", touchLayout());
        return bundle;
    }
}
