package dev.banteg.alice;

import android.content.Context;
import android.util.Log;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;

/**
 * What the last run left behind.
 *
 * A phone has no terminal, so both halves of the port write their failure to
 * the same place: native code puts the reason for a fatal error, or the signal
 * and address of a fault, into {@code crash.txt}; the uncaught exception
 * handler below appends Java stack traces to the same file. Native code also
 * mirrors its console into {@code alice.log}, which is what is left when the
 * system kills the process before it can say anything.
 *
 * The launcher offers both, because "it closed when I pressed Play" is not
 * something anyone can act on.
 */
final class CrashLog {
    private static final String TAG = "AliceCrash";
    private static final long LIMIT = 128 * 1024;
    private static final int SHOWN = 12 * 1024;

    private CrashLog() {}

    /** The directory the engine was told to use as its profile. */
    private static File profile(Context context) {
        return new File(new Settings(context).profileDir(context));
    }

    static File crashFile(Context context) {
        return new File(profile(context), "crash.txt");
    }

    static File logFile(Context context) {
        return new File(profile(context), "alice.log");
    }

    /** Records Java-side crashes; the native side writes the same file itself. */
    static void install(final Context context) {
        final Thread.UncaughtExceptionHandler previous = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, error) -> {
            append(context, "Java crash on " + thread.getName() + "\n" + Log.getStackTraceString(error));
            if (previous != null) previous.uncaughtException(thread, error);
        });
    }

    /** Records a failure the caller already produced a message for. */
    static void record(Context context, String text) {
        append(context, text);
    }

    private static void append(Context context, String text) {
        File file = crashFile(context);
        File parent = file.getParentFile();
        if (parent != null && !parent.isDirectory() && !parent.mkdirs()) return;
        if (file.length() > LIMIT) {
            //noinspection ResultOfMethodCallIgnored
            file.delete();
        }
        try (FileOutputStream out = new FileOutputStream(file, true)) {
            out.write((text + "\n\n").getBytes("UTF-8"));
        } catch (IOException e) {
            Log.w(TAG, "Cannot write " + file, e);
        }
    }

    /** True when the last run ended with a message worth showing. */
    static boolean hasCrash(Context context) {
        return crashFile(context).isFile() && crashFile(context).length() > 0;
    }

    /** The crash report, or the tail of the engine log when it died silently. */
    static String report(Context context) {
        String crash = read(crashFile(context));
        if (!crash.isEmpty()) return crash;
        String log = read(logFile(context));
        if (log.isEmpty()) return "";
        return "The engine stopped without a message, so the system killed it or it "
                + "exited on its own. Last output:\n\n" + tail(log, SHOWN);
    }

    static void clear(Context context) {
        //noinspection ResultOfMethodCallIgnored
        crashFile(context).delete();
        //noinspection ResultOfMethodCallIgnored
        logFile(context).delete();
    }

    private static String read(File file) {
        if (!file.isFile()) return "";
        try (FileInputStream in = new FileInputStream(file)) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buffer = new byte[16 * 1024];
            int total = 0;
            int count;
            while (total < LIMIT && (count = in.read(buffer)) > 0) {
                out.write(buffer, 0, count);
                total += count;
            }
            return out.toString("UTF-8");
        } catch (IOException e) {
            Log.w(TAG, "Cannot read " + file, e);
            return "";
        }
    }

    private static String tail(String text, int limit) {
        return text.length() <= limit ? text : "…\n" + text.substring(text.length() - limit);
    }
}
