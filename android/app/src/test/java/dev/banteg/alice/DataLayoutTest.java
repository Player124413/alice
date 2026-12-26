package dev.banteg.alice;

import static org.junit.Assert.assertEquals;

import java.util.Arrays;
import java.util.Collections;
import org.junit.Test;

/**
 * The import layout decision runs on a plain JVM: it only looks at the picked
 * folder's name and its direct children. These cases are the ones players hit:
 * picking the installation root, the base folder, the 2011 bin folder, and a
 * base folder that was renamed or came from a translated release.
 */
public final class DataLayoutTest {
    private static DataLayout.Kind decide(String name, String... children) {
        return DataLayout.decide(name, Arrays.asList(children));
    }

    @Test
    public void installationRootKeepsItsLayout() {
        assertEquals(DataLayout.Kind.ROOT,
                decide("Alice Madness Returns", "base", "bin", "autorun.inf", "setup.exe"));
        assertEquals(DataLayout.Kind.ROOT, decide("Alice", "bin", "alice.exe"));
    }

    @Test
    public void pickedBaseFolderIsCopiedIntoBase() {
        assertEquals(DataLayout.Kind.BASE,
                decide("base", "pak0.pk3", "pak1_large.pk3", "INT", "Movies"));
    }

    @Test
    public void folderNamedBaseWinsOverItsContents() {
        // Windows hands the picker whatever case the folder has on disk.
        assertEquals(DataLayout.Kind.BASE, decide("Base", "Pak0.pk3"));
        assertEquals(DataLayout.Kind.BASE, decide("BASE ", "pak0.pk3"));
    }

    @Test
    public void binFolderStaysBinSoThe2011LayoutSurvives() {
        assertEquals(DataLayout.Kind.BIN, decide("bin", "base", "alice.exe"));
        assertEquals(DataLayout.Kind.BIN, decide("Bin", "base"));
    }

    @Test
    public void renamedBaseFolderIsRecognisedByItsPaks() {
        assertEquals(DataLayout.Kind.BASE, decide("Alice - Madness Returns", "pak0.pk3", "pak3.pk3"));
        assertEquals(DataLayout.Kind.BASE, decide("", "PAK0.PK3"));
    }

    @Test
    public void unknownFolderFallsBackToAPlainCopy() {
        assertEquals(DataLayout.Kind.ROOT, DataLayout.decide(null, null));
        assertEquals(DataLayout.Kind.ROOT, decide("Downloads", "readme.txt"));
        assertEquals(DataLayout.Kind.ROOT, DataLayout.decide("Games", Collections.<String>emptyList()));
    }

    @Test
    public void prefixesMatchTheLayoutTheEngineValidates() {
        assertEquals("", DataLayout.Kind.ROOT.prefix);
        assertEquals("base", DataLayout.Kind.BASE.prefix);
        assertEquals("bin", DataLayout.Kind.BIN.prefix);
    }
}
