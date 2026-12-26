package dev.banteg.alice;

import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.StatFs;
import android.provider.DocumentsContract;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;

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

    private static final String TAG = "AliceData";
    /** How deep a picked tree is searched for base/pak0.pk3 after the copy. */
    private static final int SEARCH_DEPTH = 3;
    private static final int SEARCH_DIRS = 256;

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
        return resolve(imported);
    }

    /** Edition of a directory that holds base/ or bin/base/ directly. */
    private static Edition exact(File directory) {
        if (directory == null || !directory.isDirectory()) return Edition.MISSING;
        if (holds(directory, "base/pak0.pk3")) return Edition.DISC_2000;
        if (holds(directory, "bin/base/pak0.pk3")) return Edition.WINDOWS_2011;
        return Edition.MISSING;
    }

    /**
     * Case-insensitive check for a relative file path.
     *
     * Copies made on Windows, and some repacks, spell the paks PAK0.PK3; the
     * engine's pak scan is case-insensitive but a plain isFile() lookup is not,
     * which made a folder that visibly holds pak0.pk3 report it missing.
     */
    private static boolean holds(File root, String path) {
        File current = root;
        for (String part : path.split("/")) {
            File next = new File(current, part);
            if (!next.exists()) {
                File[] entries = current.listFiles();
                next = null;
                if (entries == null) return false;
                for (File entry : entries) {
                    if (entry.getName().equalsIgnoreCase(part)) {
                        next = entry;
                        break;
                    }
                }
                if (next == null) return false;
            }
            current = next;
        }
        return current.isFile();
    }

    /**
     * The imported directory, or the installation inside it.
     *
     * A player who picks the game's own folder, or a copy that kept the
     * installer's nesting, still ends up with the paks two or three levels
     * below the import directory. Looking for them is cheaper than asking the
     * player to pick again, and it keeps --data pointing at the directory the
     * engine actually wants.
     */
    public static File resolve(File imported) {
        if (imported == null || !imported.isDirectory()) return imported;
        if (exact(imported) != Edition.MISSING) return imported;
        List<File> level = new ArrayList<>();
        level.add(imported);
        int visited = 0;
        for (int depth = 0; depth < SEARCH_DEPTH && !level.isEmpty(); depth++) {
            List<File> next = new ArrayList<>();
            for (File directory : level) {
                File[] children = directory.listFiles();
                if (children == null) continue;
                for (File child : children) {
                    if (!child.isDirectory() || child.getName().startsWith(".")) continue;
                    if (++visited > SEARCH_DIRS) {
                        Log.w(TAG, "Giving up the search under " + imported + " after " + SEARCH_DIRS + " folders");
                        return imported;
                    }
                    if (exact(child) != Edition.MISSING) {
                        Log.i(TAG, "Game data found in " + child + ", not in " + imported);
                        return child;
                    }
                    next.add(child);
                }
            }
            level = next;
        }
        return imported;
    }

    public static Edition detect(File imported) {
        return exact(resolve(imported));
    }

    private static File baseDir(File imported) {
        File root = resolve(imported);
        return exact(root) == Edition.WINDOWS_2011 ? new File(root, "bin") : root;
    }

    /** How many files the import wrote, for the failure message. */
    public static int countFiles(File root) {
        File[] files = root == null ? null : root.listFiles();
        if (files == null) return 0;
        int total = 0;
        for (File file : files) total += file.isDirectory() ? countFiles(file) : 1;
        return total;
    }

    /** Display name of the picked folder, as the picker shows it. */
    public static String pickedName(Context context, Uri tree) {
        try {
            Uri root = DocumentsContract.buildDocumentUriUsingTree(
                    tree, DocumentsContract.getTreeDocumentId(tree));
            String name = childName(context.getContentResolver(), root);
            return name == null || name.isEmpty() ? "?" : name;
        } catch (RuntimeException e) {
            return "?";
        }
    }

    /** Direct children of the picked folder, for the failure message. */
    public static List<String> listing(Context context, Uri tree, int limit) {
        List<String> names = new ArrayList<>();
        try {
            ContentResolver resolver = context.getContentResolver();
            Uri root = DocumentsContract.buildDocumentUriUsingTree(
                    tree, DocumentsContract.getTreeDocumentId(tree));
            for (String id : children(resolver, root)) {
                if (names.size() >= limit) {
                    names.add("…");
                    break;
                }
                Uri child = DocumentsContract.buildDocumentUriUsingTree(root, id);
                String name = childName(resolver, child);
                if (name != null && !name.isEmpty()) names.add(name);
            }
        } catch (RuntimeException e) {
            Log.w(TAG, "Cannot list the picked folder", e);
        }
        return names;
    }

    /** Where the picked folder has to be copied, decided from its name and contents. */
    public static DataLayout.Kind layout(ContentResolver resolver, Uri rootDocument) {
        String name = childName(resolver, rootDocument);
        Set<String> names = new LinkedHashSet<>();
        for (String id : children(resolver, rootDocument)) {
            String child = childName(resolver, DocumentsContract.buildDocumentUriUsingTree(rootDocument, id));
            if (child != null) names.add(child);
        }
        DataLayout.Kind kind = DataLayout.decide(name, names);
        Log.i(TAG, "Picked '" + name + "' with " + names + " -> " + kind);
        return kind;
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
            if (!holds(base, name)) absent.add(name);
        }
        boolean textures = false;
        for (String name : TEXTURES) {
            if (holds(base, name)) textures = true;
        }
        if (!textures) absent.add(TEXTURES[0] + " or " + TEXTURES[1]);
        if (edition == Edition.WINDOWS_2011) {
            for (String name : UPDATED) {
                if (!holds(base, name)) absent.add(name);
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
            while (cursor != null && cursor.moveToNext()) {
                String id = cursor.getString(0);
                if (id != null && !id.isEmpty()) ids.add(id);
            }
        } catch (RuntimeException e) {
            Log.w(TAG, "Cannot list " + document, e);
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

    /**
     * Recursive copy of the picked folder into {@code destination}.
     *
     * The tree lands in the subdirectory {@link DataLayout} asks for, so picking
     * the base folder, the bin folder or the installation root all end up as
     * the layout the engine validates.
     */
    public static long importTree(Context context, Uri tree, File destination, Progress progress)
            throws IOException {
        ContentResolver resolver = context.getContentResolver();
        Uri rootDocument = DocumentsContract.buildDocumentUriUsingTree(
                tree, DocumentsContract.getTreeDocumentId(tree));
        DataLayout.Kind kind = layout(resolver, rootDocument);
        File target = kind.prefix.isEmpty() ? destination : new File(destination, kind.prefix);
        Log.i(TAG, "Importing into " + target);
        long[] copied = new long[1];
        copyDirectory(resolver, rootDocument, target, progress, copied);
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
