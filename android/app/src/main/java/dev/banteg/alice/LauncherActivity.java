package dev.banteg.alice;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

/**
 * First screen: import the player's own game data, pick a graphics and touch
 * profile, then start the engine. Everything is plain platform views so the
 * launcher builds without AndroidX and stays a few hundred kilobytes.
 */
public class LauncherActivity extends Activity {
    private static final int REQUEST_TREE = 4611;
    private static final int BG = Color.rgb(10, 8, 7);
    private static final int CARD = Color.rgb(22, 18, 15);
    private static final int BONE = Color.rgb(232, 219, 192);
    private static final int ASH = Color.rgb(168, 152, 126);
    private static final int BLOOD = Color.rgb(122, 32, 30);
    private static final int BRASS = Color.rgb(150, 114, 62);

    private Settings settings;
    private final Handler main = new Handler(Looper.getMainLooper());
    private TextView dataStatus;
    private Button play;
    private File dataDir;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        CrashLog.install(this);
        settings = new Settings(this);
        dataDir = new File(settings.gameDataDir(this));
        setContentView(buildUi());
        refreshData();
        showLastCrash();
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }

    @Override
    protected void onResume() {
        super.onResume();
        // A run that dies brings the launcher back to the front; the report is
        // ready by then, so the player sees why instead of a closed window.
        showLastCrash();
    }

    // ---------------------------------------------------------------- layout

    private View buildUi() {
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(BG);
        LinearLayout root = column();
        int pad = dp(18);
        root.setPadding(pad, dp(28), pad, dp(28));
        scroll.addView(root);

        TextView title = label("ALICE", 44, BONE, Typeface.create("serif", Typeface.BOLD));
        title.setLetterSpacing(0.28f);
        root.addView(title, match());
        TextView subtitle = label("American McGee's Alice · native Android port", 13, ASH,
                Typeface.create("serif", Typeface.NORMAL));
        subtitle.setPadding(0, dp(2), 0, dp(18));
        root.addView(subtitle, match());

        root.addView(section("Game data"));
        dataStatus = label("", 13, BONE, Typeface.create("sans-serif", Typeface.NORMAL));
        LinearLayout dataCard = card();
        dataCard.addView(dataStatus, match());
        LinearLayout dataButtons = row();
        dataCard.addView(dataButtons, match());
        dataButtons.addView(button("Import folder", v -> pickFolder()), weight());
        dataButtons.addView(button("Verify", v -> verifyData()), weight());
        dataButtons.addView(button("Remove", v -> confirmRemove()), weight());
        LinearLayout logRow = row();
        dataCard.addView(logRow, match());
        logRow.addView(button("Last log", v -> showReport()), weight());
        logRow.addView(button("Copy log", v -> copyLog()), weight());
        root.addView(dataCard, match());

        root.addView(section("Graphics"));
        LinearLayout graphics = card();
        graphics.addView(label("Quality preset", 12, ASH, Typeface.DEFAULT));
        LinearLayout presets = row();
        String[] names = Settings.QUALITY_NAMES;
        Button[] presetButtons = new Button[names.length];
        for (int i = 0; i < names.length; i++) {
            final int value = i;
            Button b = button(names[i], v -> {
                settings.setQuality(value);
                updatePresets(presetButtons, value);
            });
            presetButtons[i] = b;
            presets.addView(b, weight());
        }
        graphics.addView(presets, match());
        updatePresets(presetButtons, settings.quality());
        graphics.addView(label("Frame target", 12, ASH, Typeface.DEFAULT));
        Spinner fps = spinner(Settings.FPS_NAMES, settings.fpsTarget());
        fps.setOnItemSelectedListener(new SimpleItemSelected(index -> settings.setFpsTarget(index)));
        graphics.addView(fps, match());
        TextView hint = label("Balanced starts at 90% resolution and adjusts the scale while you play, "
                + "so heavy rooms fall to 70% instead of dropping frames. "
                + "Performance and Quality stay where you put them.", 11, ASH, Typeface.DEFAULT);
        hint.setPadding(0, dp(8), 0, 0);
        graphics.addView(hint, match());
        root.addView(graphics, match());

        root.addView(section("Touch controls"));
        LinearLayout touch = card();
        touch.addView(label("Layout", 12, ASH, Typeface.DEFAULT));
        Spinner layout = spinner(Settings.TOUCH_PRESETS, settings.touchPreset());
        layout.setOnItemSelectedListener(new SimpleItemSelected(index -> {
            settings.setTouchPreset(index);
            settings.setTouchLayout("");
            Toast.makeText(this, "Layout applies on the next launch", Toast.LENGTH_SHORT).show();
        }));
        touch.addView(layout, match());
        touch.addView(label("Opacity", 12, ASH, Typeface.DEFAULT));
        SeekBar opacity = new SeekBar(this);
        opacity.setMax(80);
        opacity.setProgress(Math.round((settings.touchOpacity() - 0.2f) * 100f));
        opacity.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar bar, int value, boolean fromUser) {
                settings.setTouchOpacity(0.2f + value / 100f);
            }
            @Override public void onStartTrackingTouch(SeekBar bar) {}
            @Override public void onStopTrackingTouch(SeekBar bar) {}
        });
        touch.addView(opacity, match());
        TextView editorHint = label("While playing, tap with three fingers to open the layout "
                + "editor: drag any control, pinch to resize, and the result is saved with the profile.",
                11, ASH, Typeface.DEFAULT);
        editorHint.setPadding(0, dp(8), 0, 0);
        touch.addView(editorHint, match());
        root.addView(touch, match());

        root.addView(section("Language"));
        LinearLayout language = card();
        Spinner languages = spinner(Settings.LANGUAGE_NAMES, languageIndex());
        languages.setOnItemSelectedListener(new SimpleItemSelected(index -> {
            settings.setLanguage(Settings.LANGUAGES[index]);
            Toast.makeText(this, "Language applies on the next launch", Toast.LENGTH_SHORT).show();
        }));
        language.addView(languages, match());
        language.addView(label("The 2011 edition ships German, French and Spanish speech and menus. "
                + "The 2000 disc always plays in English.", 11, ASH, Typeface.DEFAULT), match());
        root.addView(language, match());

        play = new Button(this);
        play.setText("PLAY");
        play.setTextSize(TypedValue.COMPLEX_UNIT_SP, 20);
        play.setTextColor(Color.rgb(250, 240, 218));
        play.setTypeface(Typeface.create("serif", Typeface.BOLD));
        play.setBackground(rounded(BLOOD, dp(3), BRASS));
        play.setPadding(0, dp(14), 0, dp(14));
        play.setOnClickListener(v -> launch(false));
        LinearLayout.LayoutParams playParams = match();
        playParams.topMargin = dp(20);
        root.addView(play, playParams);

        TextView footer = label("Bring your own copy of the game. Retail data stays on this device; "
                + "the source reconstruction's provenance review is still open, so keep builds private.",
                10, ASH, Typeface.DEFAULT);
        footer.setPadding(0, dp(14), 0, 0);
        root.addView(footer, match());
        return scroll;
    }

    private void updatePresets(Button[] buttons, int active) {
        for (int i = 0; i < buttons.length; i++) {
            boolean on = i == active;
            buttons[i].setBackground(rounded(on ? BLOOD : Color.rgb(32, 26, 21), dp(3),
                    on ? BRASS : Color.rgb(58, 46, 34)));
            buttons[i].setTextColor(on ? BONE : ASH);
        }
    }

    private int languageIndex() {
        for (int i = 0; i < Settings.LANGUAGES.length; i++) {
            if (Settings.LANGUAGES[i].equals(settings.language())) return i;
        }
        return 0;
    }

    // ------------------------------------------------------------------ data

    private void refreshData() {
        GameData.Edition edition = GameData.detect(dataDir);
        if (edition == GameData.Edition.MISSING) {
            String entries = join(topLevel(dataDir, 8), ", ");
            dataStatus.setText("No game data imported."
                    + (entries.isEmpty() ? "" : "\nFound in " + dataDir.getName() + ": " + entries)
                    + "\nTap Import folder and choose your Alice installation — the folder holding "
                    + "base/ or bin/, or the base folder itself.");
            play.setEnabled(false);
            play.setAlpha(0.45f);
            return;
        }
        long bytes = GameData.size(dataDir);
        List<String> missing = GameData.missing(dataDir);
        if (missing.isEmpty()) {
            dataStatus.setText(GameData.describe(dataDir) + " · " + megabytes(bytes) + "\n"
                    + dataDir.getAbsolutePath());
            play.setEnabled(true);
            play.setAlpha(1f);
        } else {
            dataStatus.setText(GameData.describe(dataDir) + " · incomplete\nMissing: "
                    + join(missing, ", "));
            play.setEnabled(false);
            play.setAlpha(0.45f);
        }
    }

    /**
     * Explains a failed import: what was picked, what the picker returned and
     * how much reached app storage. A provider that hands back nothing is the
     * most common reason a folder "with pak0.pk3 in it" imports empty.
     */
    private String describeFailure(String message, String picked, String listing, int files, long bytes) {
        StringBuilder text = new StringBuilder(message == null
                ? "The folder is not a complete Alice installation."
                : message);
        text.append("\n\nPicked: ").append(picked);
        if (!listing.isEmpty()) text.append(" (").append(listing).append(')');
        text.append("\nCopied: ").append(files).append(" files, ").append(megabytes(bytes));
        if (files == 0) {
            text.append("\n\nThe document provider returned nothing to copy. Open the folder once in "
                    + "the device's Files app and import again, or move the installation to internal "
                    + "storage.");
        }
        text.append("\n\nPick the installation folder that contains base/ or bin/, or the base or bin "
                + "folder itself; all three are accepted.");
        return text.toString();
    }

    // String.join() is API 26; the launcher supports API 21.
    private static String join(List<String> values, String separator) {
        StringBuilder text = new StringBuilder();
        for (int i = 0; i < values.size(); i++) {
            if (i > 0) text.append(separator);
            text.append(values.get(i));
        }
        return text.toString();
    }

    private static List<String> topLevel(File directory, int limit) {
        List<String> names = new ArrayList<>();
        File[] children = directory.listFiles();
        if (children == null) return names;
        java.util.Arrays.sort(children);
        for (File child : children) {
            if (names.size() >= limit) {
                names.add("…");
                break;
            }
            names.add(child.getName());
        }
        return names;
    }

    private static String megabytes(long bytes) {
        return String.format(java.util.Locale.US, "%.1f GB", bytes / (1024.0 * 1024.0 * 1024.0));
    }

    private void pickFolder() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        try {
            startActivityForResult(intent, REQUEST_TREE);
        } catch (RuntimeException e) {
            Toast.makeText(this, "This device has no document picker", Toast.LENGTH_LONG).show();
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_TREE || resultCode != RESULT_OK || data == null) return;
        Uri tree = data.getData();
        if (tree == null) return;
        try {
            getContentResolver().takePersistableUriPermission(tree, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException ignored) {
            // The copy below still works while this grant lasts.
        }
        importData(tree);
    }

    private void importData(Uri tree) {
        if (GameData.detect(dataDir) != GameData.Edition.MISSING) {
            new AlertDialog.Builder(this)
                    .setTitle("Replace game data?")
                    .setMessage("Existing imported data will be deleted first.")
                    .setPositiveButton("Replace", (dialog, which) -> startImport(tree))
                    .setNegativeButton("Cancel", null)
                    .show();
            return;
        }
        startImport(tree);
    }

    private void startImport(Uri tree) {
        File target = dataDir;
        ProgressBar bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(100);
        TextView status = label("Preparing…", 12, BONE, Typeface.DEFAULT);
        LinearLayout box = column();
        box.setPadding(dp(20), dp(16), dp(20), dp(4));
        box.addView(status, match());
        box.addView(bar, match());
        AlertDialog dialog = new AlertDialog.Builder(this)
                .setTitle("Importing game data")
                .setView(box)
                .setNegativeButton("Cancel", (d, which) -> cancelled = true)
                .setCancelable(false)
                .create();
        dialog.show();
        cancelled = false;
        final long[] lastReport = {System.nanoTime()};
        new Thread(() -> {
            boolean ok = false;
            String error = null;
            try {
                GameData.delete(target);
                //noinspection ResultOfMethodCallIgnored
                target.mkdirs();
                long started = System.nanoTime();
                long[] copied = new long[1];
                GameData.importTree(this, tree, target, (bytes, total, name) -> {
                    copied[0] = bytes;
                    long now = System.nanoTime();
                    if (now - lastReport[0] < 200_000_000L) return !cancelled;
                    lastReport[0] = now;
                    double seconds = Math.max(0.001, (now - started) / 1e9);
                    double rate = bytes / seconds / (1024 * 1024);
                    main.post(() -> {
                        status.setText(String.format(java.util.Locale.US,
                                "%.0f MB · %.0f MB/s · %s", bytes / 1048576.0, rate, name));
                    });
                    return !cancelled;
                });
                List<String> missing = GameData.missing(target);
                ok = missing.isEmpty();
                if (!ok) error = "Missing: " + join(missing, ", ");
            } catch (IOException e) {
                error = e.getMessage();
            } catch (RuntimeException e) {
                error = String.valueOf(e);
            }
            final boolean success = ok;
            final String message = error;
            final int files = GameData.countFiles(target);
            final long bytes = GameData.size(target);
            final String picked = GameData.pickedName(this, tree);
            final String listing = join(GameData.listing(this, tree, 8), ", ");
            main.post(() -> {
                if (dialog.isShowing()) dialog.dismiss();
                if (success) {
                    // Store the directory that actually holds base/: a picked
                    // base or bin folder lands one level down after the import.
                    settings.setGameDataDir(GameData.root(target).getAbsolutePath());
                    refreshData();
                    Toast.makeText(this, "Game data imported", Toast.LENGTH_SHORT).show();
                } else {
                    GameData.delete(target);
                    refreshData();
                    new AlertDialog.Builder(this)
                            .setTitle("Import failed")
                            .setMessage(describeFailure(message, picked, listing, files, bytes))
                            .setPositiveButton("OK", null)
                            .show();
                }
            });
        }, "alice-import").start();
    }

    private volatile boolean cancelled;

    private void verifyData() {
        List<String> missing = GameData.missing(dataDir);
        if (missing.isEmpty()) {
            long bytes = GameData.size(dataDir);
            new AlertDialog.Builder(this)
                    .setTitle("Game data is complete")
                    .setMessage(GameData.describe(dataDir) + "\n" + megabytes(bytes) + "\n"
                            + dataDir.getAbsolutePath())
                    .setPositiveButton("OK", null)
                    .show();
        } else {
            new AlertDialog.Builder(this)
                    .setTitle("Game data is incomplete")
                    .setMessage("Missing:\n" + join(missing, "\n"))
                    .setPositiveButton("OK", null)
                    .show();
        }
    }

    private void confirmRemove() {
        new AlertDialog.Builder(this)
                .setTitle("Remove imported data?")
                .setMessage("Saves stay in the profile folder; the copied game files are deleted.")
                .setPositiveButton("Remove", (dialog, which) -> {
                    GameData.delete(dataDir);
                    refreshData();
                })
                .setNegativeButton("Cancel", null)
                .show();
    }

    // ---------------------------------------------------------- diagnostics

    /**
     * A run that died leaves a report behind; showing it on the next start is
     * the only way a player can tell us what happened, because the app has no
     * visible console on a phone.
     */
    private void showLastCrash() {
        if (!CrashLog.hasCrash(this)) return;
        File file = CrashLog.crashFile(this);
        long stamp = file.length() * 31 + file.lastModified();
        // Coming back from a run that died shows the report at once, without
        // showing the same report again on every resume.
        if (stamp == shownCrash) return;
        shownCrash = stamp;
        showReport();
    }

    private long shownCrash;

    /** Copies the report straight to the clipboard, for pasting into a bug report. */
    private void copyLog() {
        String report = CrashLog.report(this);
        if (report.isEmpty()) {
            Toast.makeText(this, "Nothing recorded yet", Toast.LENGTH_SHORT).show();
            return;
        }
        copyToClipboard(report);
        Toast.makeText(this, "Log copied", Toast.LENGTH_SHORT).show();
    }

    private void copyToClipboard(String text) {
        android.content.ClipboardManager clipboard =
                (android.content.ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
        if (clipboard != null) {
            clipboard.setPrimaryClip(android.content.ClipData.newPlainText("Alice log", text));
        }
    }

    private void showReport() {
        String report = CrashLog.report(this);
        if (report.isEmpty()) {
            Toast.makeText(this, "Nothing recorded yet", Toast.LENGTH_SHORT).show();
            return;
        }
        TextView body = label(report, 11, BONE, Typeface.MONOSPACE);
        body.setTextIsSelectable(true);
        int pad = dp(14);
        ScrollView scroll = new ScrollView(this);
        scroll.setPadding(pad, pad, pad, pad);
        scroll.addView(body, match());
        new AlertDialog.Builder(this)
                .setTitle("Last run")
                .setView(scroll)
                .setPositiveButton("Copy", (dialog, which) -> {
                    copyToClipboard(report);
                    Toast.makeText(this, "Copied", Toast.LENGTH_SHORT).show();
                })
                .setNeutralButton("Clear", (dialog, which) -> CrashLog.clear(this))
                .setNegativeButton("Close", null)
                .show();
    }

    // ------------------------------------------------------------------ play

    private void launch(boolean editor) {
        if (!play.isEnabled() && !editor) return;
        long free = GameData.freeSpace(dataDir);
        if (free > 0 && free < 32L * 1024 * 1024) {
            Toast.makeText(this, "Less than 32 MB free for saves", Toast.LENGTH_LONG).show();
        }
        Bundle bundle = settings.engineArguments(this);
        Intent intent = new Intent(this, AliceActivity.class);
        intent.putExtra("data", bundle.getString("data"));
        intent.putExtra("profile", bundle.getString("profile"));
        intent.putExtra("language", bundle.getString("language"));
        intent.putExtra("quality", bundle.getInt("quality"));
        intent.putExtra("fps", bundle.getInt("fps"));
        intent.putExtra("scale", settings.renderScale());
        intent.putExtra("stats", bundle.getBoolean("stats"));
        startActivity(intent);
    }

    // ----------------------------------------------------------------- views

    private interface OnClick {
        void onClick(View view);
    }

    private interface OnItem {
        void onSelected(int index);
    }

    private LinearLayout column() {
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        return layout;
    }

    private LinearLayout row() {
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.HORIZONTAL);
        return layout;
    }

    private LinearLayout card() {
        LinearLayout layout = column();
        GradientDrawable background = rounded(CARD, dp(4), Color.rgb(52, 42, 32));
        layout.setBackground(background);
        int pad = dp(12);
        layout.setPadding(pad, pad, pad, pad);
        LinearLayout.LayoutParams params = match();
        params.bottomMargin = dp(10);
        layout.setLayoutParams(params);
        return layout;
    }

    private TextView section(String title) {
        TextView view = label(title.toUpperCase(), 12, BRASS,
                Typeface.create("sans-serif", Typeface.BOLD));
        view.setLetterSpacing(0.18f);
        view.setPadding(0, dp(14), 0, dp(6));
        return view;
    }

    private TextView label(String value, int size, int color, Typeface typeface) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(TypedValue.COMPLEX_UNIT_SP, size);
        view.setTextColor(color);
        view.setTypeface(typeface);
        view.setLineSpacing(dp(2), 1f);
        return view;
    }

    private Button button(String title, OnClick onClick) {
        Button button = new Button(this);
        button.setText(title);
        button.setAllCaps(false);
        button.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        button.setTextColor(ASH);
        button.setBackground(rounded(Color.rgb(32, 26, 21), dp(3), Color.rgb(58, 46, 34)));
        button.setOnClickListener(onClick::onClick);
        LinearLayout.LayoutParams params = weight();
        params.setMargins(dp(3), dp(6), dp(3), 0);
        button.setLayoutParams(params);
        return button;
    }

    private Spinner spinner(String[] values, int selected) {
        Spinner spinner = new Spinner(this);
        ArrayAdapter<String> adapter = new ArrayAdapter<>(this,
                android.R.layout.simple_spinner_dropdown_item, values);
        spinner.setAdapter(adapter);
        spinner.setSelection(Math.max(0, Math.min(values.length - 1, selected)));
        spinner.setPadding(0, dp(4), 0, dp(4));
        return spinner;
    }

    private GradientDrawable rounded(int fill, int radius, int stroke) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setColor(fill);
        drawable.setCornerRadius(radius);
        drawable.setStroke(dp(1), stroke);
        return drawable;
    }

    private LinearLayout.LayoutParams match() {
        return new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    private LinearLayout.LayoutParams weight() {
        return new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private final class SimpleItemSelected implements android.widget.AdapterView.OnItemSelectedListener {
        private final OnItem callback;

        SimpleItemSelected(OnItem callback) {
            this.callback = callback;
        }

        @Override
        public void onItemSelected(android.widget.AdapterView<?> parent, View view, int position, long id) {
            callback.onSelected(position);
        }

        @Override
        public void onNothingSelected(android.widget.AdapterView<?> parent) {}
    }
}
