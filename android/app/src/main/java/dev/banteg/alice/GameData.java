package dev.banteg.alice;

import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.StatFs;
import android.provider.DocumentsContract;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;

/**
 * Copies a player's own Alice installation into app storage.
 *
 * Android's scoped storage does not hand a native engine a usable path, so the
 * launcher reads the folder the player picks through the system document
 * provider once and writes a plain copy. The engine then runs against a normal
 * directory tree with the layout it already validates: either
 * {@code base/pak0.pk3} at the root (2000 disc) or {@code bin/base/pak0.pk3}
 * (2011 update). Nothing is downloaded and nothing leaves the device.
 */
public final class GameData {
    /** Files the launcher checks before enabling Play, mirroring media.c. */
    private static final String[] COMMON = {
            "base/pak0.pk3", "base/pak2.pk3", "base/pak3.pk3", "base/pak4_english.pk3",
    };
    private static final String[] TEXTURES = {"base/pak1_large.pk3", "base/pak1_small.pk3"};
    private static final String[] UPDATED = {
            "base/pak5_mod.pk3", "base/default_pc.cfg", "base/INT/main2.urc", "base/INT/title.urc",
            "base/INT/newgame2.urc", "base/INT/loadsave2.urc", "base/INT/controls2.urc",
            "base/INT/quit2.urc", "base/INT/legalplate.tga",
    };

    public enum Edition { MISSING, DISC_2000, WINDOWS_2011 }

    public interface Progress {
        /** @return false to cancel the import. */
        boolean update(long copied, long total, String name);
    }

    private GameData() {}

    public static File defaultDataDir(Context context) {
        File base = context.getExternalFilesDir(null);
        if (base == null) base = context.getFilesDir();
        return new File(base, "gamedata");
    }

    public static File defaultProfileDir(Context context) {
        File base = context.getExternalFilesDir(null);
        if (base == null) base = context.getFilesDir();
        return new File(base, "profile");
    }

    /** Root that should be passed as --data; the engine detects bin/ itself. */
    public static File root(File imported) {
        return imported;
    }

    public static Edition detect(File imported) {
        if (imported == null || !imported.isDirectory()) return Edition.MISSING;
        if (new File(imported, "base/pak0.pk3").isFile()) return Edition.DISC_2000;
        if (new File(imported, "bin/base/pak0.pk3").isFile()) return Edition.WINDOWS_2011;
        return Edition.MISSING;
    }

    private static File baseDir(File imported) {
        return detect(imported) == Edition.WINDOWS_2011 ? new File(imported, "bin") : imported;
    }

    public static List<String> missing(File imported) {
        List<String> absent = new ArrayList<>();
        Edition edition = detect(imported);
        if (edition == Edition.MISSING) {
            absent.add("base/pak0.pk3");
            return absent;
        }
        File base = baseDir(imported);
        for (String name : COMMON) {
            if (!new File(base, name).isFile()) absent.add(name);
        }
        boolean textures = false;
        for (String name : TEXTURES) {
            if (new File(base, name).isFile()) textures = true;
        }
        if (!textures) absent.add(TEXTURES[0] + " or " + TEXTURES[1]);
        if (edition == Edition.WINDOWS_2011) {
            for (String name : UPDATED) {
                if (!new File(base, name).isFile()) absent.add(name);
            }
        }
        return absent;
    }

    public static String describe(File imported) {
        Edition edition = detect(imported);
        switch (edition) {
            case DISC_2000: return "2000 disc edition";
            case WINDOWS_2011: return "2011 Windows edition";
            default: return "No game data";
        }
    }

    public static long size(File root) {
        long total = 0;
        File[] files = root.listFiles();
        if (files == null) return 0;
        for (File file : files) {
            total += file.isDirectory() ? size(file) : file.length();
        }
        return total;
    }

    public static long freeSpace(File path) {
        try {
            StatFs stat = new StatFs(path.getAbsolutePath());
            return stat.getAvailableBytes();
        } catch (RuntimeException e) {
            return 0;
        }
    }

    public static void delete(File root) {
        deleteRecursive(root);
    }

    private static void deleteRecursive(File file) {
        if (file.isDirectory()) {
            File[] children = file.listFiles();
            if (children != null) for (File child : children) deleteRecursive(child);
        }
        //noinspection ResultOfMethodCallIgnored
        file.delete();
    }

    private static String childName(ContentResolver resolver, Uri document) {
        String[] projection = {DocumentsContract.Document.COLUMN_DISPLAY_NAME};
        try (Cursor cursor = resolver.query(document, projection, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) return cursor.getString(0);
        } catch (RuntimeException ignored) {
            // Fall through to the last path segment.
        }
        String path = document.getLastPathSegment();
        int slash = path == null ? -1 : path.lastIndexOf('/');
        return slash >= 0 ? path.substring(slash + 1) : path;
    }

    private static String[] children(ContentResolver resolver, Uri document) {
        Uri childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(
                document, DocumentsContract.getDocumentId(document));
        List<String> ids = new ArrayList<>();
        String[] projection = {DocumentsContract.Document.COLUMN_DOCUMENT_ID};
        try (Cursor cursor = resolver.query(childrenUri, projection, null, null, null)) {
            while (cursor != null && cursor.moveToNext()) ids.add(cursor.getString(0));
        } catch (RuntimeException ignored) {
            return new String[0];
        }
        return ids.toArray(new String[0]);
    }

    private static boolean isDirectory(ContentResolver resolver, Uri document) {
        String[] projection = {DocumentsContract.Document.COLUMN_MIME_TYPE};
        try (Cursor cursor = resolver.query(document, projection, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                return DocumentsContract.Document.MIME_TYPE_DIR.equals(cursor.getString(0));
            }
        } catch (RuntimeException ignored) {
            // Treat unknown entries as files.
        }
        return false;
    }

    /** Recursive copy of the picked folder into {@code destination}. */
    public static long importTree(Context context, Uri tree, File destination, Progress progress)
            throws IOException {
        ContentResolver resolver = context.getContentResolver();
        Uri rootDocument = DocumentsContract.buildDocumentUriUsingTree(
                tree, DocumentsContract.getTreeDocumentId(tree));
        long[] copied = new long[1];
        copyDirectory(resolver, rootDocument, destination, progress, copied);
        return copied[0];
    }

    private static void copyDirectory(ContentResolver resolver, Uri document, File directory,
                                      Progress progress, long[] copied) throws IOException {
        if (!directory.isDirectory() && !directory.mkdirs())
            throw new IOException("Cannot create " + directory);
        for (String id : children(resolver, document)) {
            Uri child = DocumentsContract.buildDocumentUriUsingTree(document, id);
            String name = childName(resolver, child);
            if (name == null || name.isEmpty() || name.startsWith(".")) continue;
            File target = new File(directory, name);
            if (isDirectory(resolver, child)) {
                copyDirectory(resolver, child, target, progress, copied);
            } else {
                copyFile(resolver, child, target, name, progress, copied);
            }
        }
    }

    private static void copyFile(ContentResolver resolver, Uri document, File target, String name,
                                 Progress progress, long[] copied) throws IOException {
        long previous = 0;
        try (InputStream input = resolver.openInputStream(document)) {
            if (input == null) throw new IOException("Cannot read " + name);
            try (FileOutputStream output = new FileOutputStream(target)) {
                byte[] buffer = new byte[1 << 20];
                int read;
                while ((read = input.read(buffer)) > 0) {
                    output.write(buffer, 0, read);
                    copied[0] += read;
                    // Report every few megabytes so the UI thread is not
                    // flooded on a fast internal copy.
                    if (progress != null && copied[0] - previous >= (4L << 20)) {
                        previous = copied[0];
                        if (!progress.update(copied[0], -1, name))
                            throw new IOException("cancelled");
                    }
                }
            }
        }
        if (progress != null) progress.update(copied[0], -1, name);
    }
}
