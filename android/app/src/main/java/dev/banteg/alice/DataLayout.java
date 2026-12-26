package dev.banteg.alice;

import java.util.Collection;
import java.util.Locale;

/**
 * Where the folder the player picked sits inside an Alice installation.
 *
 * The document picker only ever hands back one folder, and players reasonably
 * pick whichever one they see first: the installation root, the {@code base}
 * folder that holds {@code pak0.pk3}, or the 2011 edition's {@code bin} folder.
 * Copying the tree exactly as picked would bury the paks at
 * {@code gamedata/pak0.pk3}, which the engine does not accept, so the launcher
 * asks this class for the directory the copy has to land in.
 *
 * Keeping the decision free of Android types also keeps it testable on a plain
 * JVM: see {@code DataLayoutTest}.
 */
final class DataLayout {
    enum Kind {
        /** The picked folder contains {@code base/} or {@code bin/}; copy as is. */
        ROOT(""),
        /** The picked folder is the {@code base} folder itself. */
        BASE("base"),
        /** The picked folder is the 2011 edition's {@code bin} folder. */
        BIN("bin");

        /** Path below the import directory that receives the copy. */
        final String prefix;

        Kind(String prefix) {
            this.prefix = prefix;
        }
    }

    private DataLayout() {}

    /**
     * @param pickedName display name of the picked folder, as the picker shows it
     * @param children   names of its direct children
     */
    static Kind decide(String pickedName, Collection<String> children) {
        String name = pickedName == null ? "" : pickedName.trim().toLowerCase(Locale.US);
        // The name wins over the contents: a bin folder holds a base folder, and
        // flattening it into base/ would move the 2011 layout the engine looks for.
        if (name.equals("bin")) return Kind.BIN;
        if (name.equals("base")) return Kind.BASE;
        if (has(children, "base") || has(children, "bin")) return Kind.ROOT;
        // The paks sit right here, so this folder is a base folder under another
        // name: a translated release, or a folder the player renamed.
        if (has(children, "pak0.pk3")) return Kind.BASE;
        return Kind.ROOT;
    }

    private static boolean has(Collection<String> children, String wanted) {
        if (children == null) return false;
        for (String child : children) {
            if (child != null && child.trim().toLowerCase(Locale.US).equals(wanted)) return true;
        }
        return false;
    }
}
