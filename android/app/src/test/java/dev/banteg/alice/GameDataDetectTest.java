package dev.banteg.alice;

import static org.junit.Assert.assertEquals;

import java.io.File;
import java.io.IOException;
import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

/**
 * Detection runs over a plain directory tree, so the shapes that broke the
 * import are reproduced here: the 2000 disc layout, the 2011 bin layout, a
 * folder that nests the installation, and paks whose names came off a
 * case-insensitive filesystem.
 */
public final class GameDataDetectTest {
    @Rule public final TemporaryFolder folder = new TemporaryFolder();

    private File touch(String path) throws IOException {
        File file = new File(folder.getRoot(), path);
        File parent = file.getParentFile();
        if (parent != null && !parent.isDirectory() && !parent.mkdirs())
            throw new IOException("cannot create " + parent);
        if (!file.createNewFile()) throw new IOException("cannot create " + file);
        return file;
    }

    @Test
    public void discLayoutIsDetected() throws IOException {
        touch("base/pak0.pk3");
        assertEquals(GameData.Edition.DISC_2000, GameData.detect(folder.getRoot()));
    }

    @Test
    public void windowsLayoutIsDetected() throws IOException {
        touch("bin/base/pak0.pk3");
        assertEquals(GameData.Edition.WINDOWS_2011, GameData.detect(folder.getRoot()));
    }

    @Test
    public void uppercasePakNamesAreAccepted() throws IOException {
        touch("base/PAK0.PK3");
        assertEquals(GameData.Edition.DISC_2000, GameData.detect(folder.getRoot()));
    }

    @Test
    public void nestedInstallationIsFound() throws IOException {
        touch("Alice Madness Returns/base/pak0.pk3");
        File nested = new File(folder.getRoot(), "Alice Madness Returns");
        assertEquals(nested, GameData.resolve(folder.getRoot()));
        assertEquals(GameData.Edition.DISC_2000, GameData.detect(folder.getRoot()));
    }

    @Test
    public void emptyDirectoryIsMissing() throws IOException {
        assertEquals(GameData.Edition.MISSING, GameData.detect(folder.getRoot()));
        assertEquals(GameData.Edition.MISSING, GameData.detect(new File(folder.getRoot(), "nope")));
    }

    @Test
    public void missingFilesAreReportedByTheirEngineName() throws IOException {
        touch("base/pak0.pk3");
        touch("base/pak1_small.pk3");
        assertEquals(3, GameData.missing(folder.getRoot()).size());
    }
}
