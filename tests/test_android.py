"""The Android port's device-independent logic runs on the build machine.

The touch layout model and the frame-budget governor are plain C with no SDL
or GL dependency, so a host compiler can exercise them. That covers the parts
most likely to regress silently: gesture ownership, preset and editor clamping,
layout text round-trips, and the resolution ladder that keeps the frame rate
steady. Everything that needs EGL or a real touchscreen is out of scope here.
"""

import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "tools" / "android_test.sh"
COMPILER = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")


@unittest.skipUnless(COMPILER, "no host C compiler")
class AndroidLogicTests(unittest.TestCase):
    def test_layout_and_governor(self):
        result = subprocess.run(
            [str(SCRIPT)], capture_output=True, text=True, timeout=120
        )
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("touch layout: PASS", result.stdout)
        self.assertIn("frame governor: PASS", result.stdout)


class TestReportTests(unittest.TestCase):
    """A failed JVM test has to reach the run page as an annotation."""

    def test_failure_becomes_an_annotation(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            (directory / "TEST-DataLayoutTest.xml").write_text(
                '<?xml version="1.0" encoding="UTF-8"?>'
                '<testsuite name="dev.banteg.alice.DataLayoutTest" tests="2">'
                '<testcase name="pickedBaseIsCopied"><failure message="expected BASE">'
                "java.lang.AssertionError: expected BASE</failure></testcase>"
                "<testcase name=\"prefixes\"/></testsuite>",
                encoding="utf-8",
            )
            result = subprocess.run(
                [sys.executable, str(ROOT / "tools/test_report.py"), str(directory)],
                capture_output=True,
                text=True,
                timeout=60,
            )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("::error title=Unit test pickedBaseIsCopied::", result.stdout)
        self.assertIn("expected BASE", result.stdout)
        self.assertNotIn("prefixes", result.stdout)


class AndroidBuildShapeTests(unittest.TestCase):
    """Checks that do not need a toolchain at all."""

    def test_gradle_lists_both_abis(self):
        properties = (ROOT / "android" / "gradle.properties").read_text()
        line = next(
            row for row in properties.splitlines() if row.startswith("aliceAbis=")
        )
        abis = line.split("=", 1)[1].split(",")
        self.assertIn("armeabi-v7a", abis)
        self.assertIn("arm64-v8a", abis)

    def test_launcher_passes_the_native_library_directory(self):
        activity = (
            ROOT / "android/app/src/main/java/dev/banteg/alice/AliceActivity.java"
        ).read_text()
        self.assertIn("--library-dir", activity)
        self.assertIn("nativeLibraryDir", activity)

    def test_import_accepts_the_base_and_bin_folders(self):
        """Players pick the base folder, not the folder that holds it.

        The copy has to land in gamedata/base (or gamedata/bin) rather than
        straight in gamedata, or the engine's base/pak0.pk3 check fails on a
        folder that clearly contains pak0.pk3.
        """
        java = ROOT / "android/app/src/main/java/dev/banteg/alice"
        data = (java / "GameData.java").read_text()
        layout = (java / "DataLayout.java").read_text()
        self.assertIn("DataLayout.Kind kind = layout(resolver, rootDocument)", data)
        self.assertIn("kind.prefix.isEmpty() ? destination : new File(destination, kind.prefix)", data)
        self.assertIn('BASE("base")', layout)
        self.assertIn('BIN("bin")', layout)
        # A picked base/bin folder ends up one level down, so --data must point
        # at the directory that holds base/, not at the import root.
        settings = (java / "Settings.java").read_text()
        self.assertIn("GameData.root(new File(gameDataDir(context)))", settings)
        self.assertIn("GameData.root(target).getAbsolutePath()",
                      (java / "LauncherActivity.java").read_text())

    def test_data_detection_ignores_name_case(self):
        data = (
            ROOT / "android/app/src/main/java/dev/banteg/alice/GameData.java"
        ).read_text()
        self.assertIn("equalsIgnoreCase(part)", data)
        self.assertIn('holds(directory, "base/pak0.pk3")', data)

    def test_nested_installations_are_resolved(self):
        data = (
            ROOT / "android/app/src/main/java/dev/banteg/alice/GameData.java"
        ).read_text()
        self.assertIn("SEARCH_DEPTH = 3", data)
        self.assertIn("public static File resolve(File imported)", data)
        self.assertIn("return exact(resolve(imported));", data)

    def test_launcher_logic_has_a_jvm_test(self):
        gradle = (ROOT / "android" / "app" / "build.gradle").read_text()
        self.assertIn("testImplementation 'junit:junit", gradle)
        tests = ROOT / "android/app/src/test/java/dev/banteg/alice"
        self.assertTrue((tests / "DataLayoutTest.java").is_file())
        self.assertTrue((tests / "GameDataDetectTest.java").is_file())
        workflow = (ROOT / ".github/workflows/android.yml").read_text()
        self.assertIn("testDebugUnitTest", workflow)

    def test_crashes_are_recorded_and_shown(self):
        """A phone has no terminal, so a failure has to leave a file behind.

        Native fatal errors, native fault signals and Java exceptions all write
        the same crash.txt, the engine mirrors its console into alice.log, and
        the launcher offers the result instead of closing silently.
        """
        java = ROOT / "android/app/src/main/java/dev/banteg/alice"
        crash = (java / "CrashLog.java").read_text()
        native = (ROOT / "native/android/platform.c").read_text()
        system = (ROOT / "native/port/system.c").read_text()

        self.assertIn('"crash.txt"', crash)
        self.assertIn('"alice.log"', crash)
        self.assertIn("setDefaultUncaughtExceptionHandler", crash)
        self.assertIn("CrashLog.install(this)", (java / "AliceActivity.java").read_text())
        self.assertIn("CrashLog.install(this)", (java / "LauncherActivity.java").read_text())
        self.assertIn("showLastCrash()", (java / "LauncherActivity.java").read_text())
        launcher = (java / "LauncherActivity.java").read_text()
        self.assertIn('"Last log"', launcher)
        self.assertIn('"Copy log"', launcher)
        self.assertIn("copyToClipboard(report)", launcher)

        self.assertIn("AliceAndroidLog", system)
        self.assertIn("--- clean exit ---", system)
        self.assertIn("fault_handler", native)
        self.assertIn("SA_SIGINFO", native)
        for sig in ("SIGSEGV", "SIGBUS", "SIGILL", "SIGFPE", "SIGABRT"):
            self.assertIn(sig, native)

    def test_every_native_method_has_its_jni_symbol(self):
        """Java's NativeBridge and the C entry points have to agree by name.

        The symbols live behind the BRIDGE(fn) macro; written as BRIDGE_fn the
        macro never expands, the build still succeeds, and the device fails at
        the first call with UnsatisfiedLinkError. That is exactly how the overlay
        used to die in onResume.
        """
        bridge = (
            ROOT / "android/app/src/main/java/dev/banteg/alice/NativeBridge.java"
        ).read_text()
        native = (ROOT / "native/android/alice_android.c").read_text()
        names = re.findall(r"public static native [\w\[\]]+ (\w+)\(", bridge)
        self.assertGreaterEqual(len(names), 19)
        self.assertNotIn("BRIDGE_", native)
        for name in names:
            self.assertRegex(
                native,
                r"JNIEXPORT ALICE_EXPORT [\w \*]+JNICALL BRIDGE\(" + name + r"\)",
                name,
            )
        self.assertIn("controlLabel(0)", bridge)
        self.assertIn('System.loadLibrary("alice")', bridge)

    def test_the_overlay_never_calls_a_missing_library(self):
        overlay = (
            ROOT / "android/app/src/main/java/dev/banteg/alice/TouchOverlayView.java"
        ).read_text()
        self.assertGreaterEqual(overlay.count("NativeBridge.loaded()"), 5)
        activity = (
            ROOT / "android/app/src/main/java/dev/banteg/alice/AliceActivity.java"
        ).read_text()
        self.assertIn("NativeBridge.loaded()", activity)
        self.assertIn("finish()", activity)

    def test_ci_checks_the_native_exports(self):
        """An APK can carry libraries that load and export nothing.

        SDL registers its JNI table from JNI_OnLoad, so the build only asks for
        a healthy number of SDL entry points rather than a specific name, and
        names lose the @VERSION suffix the NDK version script adds.
        """
        workflow = (ROOT / ".github/workflows/android.yml").read_text()
        self.assertIn("llvm-nm", workflow)
        self.assertIn("sed 's/@.*//'", workflow)
        for symbol in (
            "Java_dev_banteg_alice_NativeBridge_controlLabel",
            "SDL_main",
            "GetGameAPI",
            "GetCGameAPI",
        ):
            self.assertIn(symbol, workflow)
        self.assertIn("grep -c '^SDL_'", workflow)

    def test_manifest_requires_no_network_permission(self):
        manifest = (ROOT / "android/app/src/main/AndroidManifest.xml").read_text()
        self.assertNotIn("android.permission.INTERNET", manifest)

    def test_gles_bindings_cover_the_renderer(self):
        """Every core qgl name the renderer calls resolves on ES 2.0.

        stage_port.py --gles turns each qgl* binding into a direct gl* call or
        a Targets_* wrapper. Extension pointers (ARB/EXT) are different: the
        renderer defines those itself and video.c assigns them, so they are
        checked separately.
        """
        upstream = ROOT / ".local" / "upstream" / "src"
        if not upstream.exists():
            self.skipTest("pinned upstream source is not present")
        qgl = (upstream / "renderer" / "qgl.h").read_bytes()
        start = qgl.index(b"// extensions will")
        end = qgl.index(b"// windows systems", start)
        core = {
            "gl" + name.decode()
            for name in re.findall(rb"\*\s*qgl(\w+)\s*\)", qgl[end:])
        }
        calls = set()
        for path in upstream.rglob("*"):
            if path.suffix.lower() not in (".c", ".cpp", ".h", ".inl"):
                continue
            if "win32" in path.parts or path.name == "qgl.h":
                continue
            for name in re.findall(r"\bqgl(\w+)\s*\(", path.read_text("latin1")):
                calls.add("gl" + name)

        gles = (ROOT / "native" / "android" / "gles.h").read_text()
        provided = set(re.findall(r"#define\s+(gl\w+)", gles))
        provided |= set(re.findall(r"\b(gl\w+)\s*\(", gles))
        provided |= set(ES2.split())
        # bind_gl maps four names onto Targets_* wrappers instead of gl*.
        for name in ("DrawBuffer", "Viewport", "Scissor", "ReadPixels"):
            if "Targets_" + name in (ROOT / "native/android/targets.c").read_text():
                provided.add("gl" + name)

        missing = sorted(c for c in calls & core if c not in provided)
        self.assertEqual(missing, [])

    def test_the_gl4es_backend_is_wired_end_to_end(self):
        """The alternative fixed-function backend stays buildable.

        A phone that draws nothing through the port's own ES 2.0 shim needs a
        second data point, so the build carries gl4es as an option. Nothing in
        that option is compiled on the build machine unless the gl4es leg of the
        workflow runs, which is exactly why every piece is pinned here.
        """
        gl4es = (ROOT / "native/cmake/Gl4es.cmake").read_text()
        self.assertRegex(gl4es, r'set\(ALICE_GL4ES_REV "[0-9a-f]{40}"')
        self.assertIn('URL_HASH "SHA256=', gl4es)
        self.assertIn("FetchContent_MakeAvailable(gl4es)", gl4es)
        self.assertIn("set(NO_LOADER ON)", gl4es)
        android = (ROOT / "native/cmake/Android.cmake").read_text()
        self.assertIn('set(ALICE_GL_BACKEND "shim"', android)
        self.assertIn('ALICE_GL_BACKEND STREQUAL "gl4es"', android)
        self.assertIn("android/targets_direct.c", android)
        # The shim and the resolve pass belong to the other backend.
        self.assertIn("target_sources(alice PRIVATE android/targets.c android/gl.c)",
                      android)
        gles = (ROOT / "native/android/gles.h").read_text()
        self.assertIn("#ifndef ALICE_GL4ES", gles)
        self.assertIn('#include "gl4es_api.h"', gles)
        api = (ROOT / "native/android/gl4es_api.h").read_text()
        for name in ("glBegin", "glEnd", "glMatrixMode", "glOrtho", "glTexEnvf",
                     "glEnableClientState", "glVertex3fv", "glMultiTexCoord2fARB"):
            self.assertIn(" %s(" % name, api)
        video = (ROOT / "native/android/video.c").read_text()
        self.assertIn("initialize_gl4es();", video)
        self.assertIn("set_getprocaddress(", video)
        gradle = (ROOT / "android/app/build.gradle").read_text()
        self.assertIn("aliceGlBackend", gradle)
        self.assertIn("-DALICE_GL_BACKEND=", gradle)
        workflow = (ROOT / ".github/workflows/android.yml").read_text()
        self.assertIn("backend: [shim, gl4es]", workflow)
        self.assertIn("-PaliceGlBackend=${{ matrix.backend }}", workflow)

    def test_a_crash_report_names_the_frame(self):
        """crash.txt has to say where, not just which signal.

        "Fatal SIGABRT at address 0x..." with an empty console is unactionable,
        and it is the only thing a phone can hand back. The handler walks the
        stack and resolves each frame, which needs unwind tables on every
        Android target.
        """
        platform = (ROOT / "native/android/platform.c").read_text()
        self.assertIn("_Unwind_Backtrace", platform)
        self.assertIn("dladdr", platform)
        self.assertIn("--- stack ---", platform)
        self.assertIn("-funwind-tables",
                      (ROOT / "native/cmake/Android.cmake").read_text())
        bridge = (ROOT / "android/app/src/main/java/dev/banteg/alice/NativeBridge.java").read_text()
        self.assertIn("public static native String renderStats();", bridge)
        overlay = (ROOT / "android/app/src/main/java/dev/banteg/alice/TouchOverlayView.java").read_text()
        self.assertIn("NativeBridge.renderStats()", overlay)
        # The counters cross threads, so the string must not touch the driver.
        video = (ROOT / "native/android/video.c").read_text()
        self.assertIn("Nothing here may call into the driver", video)

    def test_gl4es_api_covers_every_renderer_call(self):
        """The gl4es header lists exactly the fixed-function calls used.

        The gl4es backend compiles the renderer against the ES 2.0 header, which
        has no OpenGL 1.x API, so android/gl4es_api.h carries the declarations.
        A reference without a declaration fails that leg of the workflow with
        "use of undeclared identifier"; this says so before the build starts,
        which matters because the renderer is recovered source, not ours.
        """
        upstream = ROOT / ".local" / "upstream" / "src"
        if not upstream.exists():
            self.skipTest("pinned upstream source is not present")
        declared = set(re.findall(
            r"\b(gl[A-Za-z0-9]+)\s*\(",
            (ROOT / "native/android/gl4es_api.h").read_text()))
        referenced = set()
        for path in upstream.rglob("*"):
            if path.suffix.lower() not in (".c", ".cpp", ".inl"):
                continue
            if "win32" in path.parts:
                continue
            referenced |= {"gl" + name for name in re.findall(
                r"\bqgl([A-Za-z0-9]+)\b", path.read_text("latin1"))}
        # ES 2.0 declares these itself. The stager routes DrawBuffer through
        # Targets_DrawBuffer, and the compiled-vertex-array pointers are defined
        # by the renderer rather than called.
        # QUAKE: glTextureEnvCombineExists is a capability flag the renderer keeps
        # next to the pointers, not an entry point.
        expected = referenced - set(ES2.split()) - {
            "glDrawBuffer", "glLockArraysEXT", "glUnlockArraysEXT",
            "glTextureEnvCombineExists"}
        missing = sorted(expected - declared)
        self.assertEqual(missing, [], "declare these in native/android/gl4es_api.h")

    def test_platform_passes_bypass_the_shim_texture_names(self):
        """targets.c owns real GL names, so the shim's remaps must not apply.

        gles.h redirects glBindTexture and friends to the shim, which keeps the
        engine's texture numbering and hands back driver names it generated
        itself. The resolve pass binds the scene texture it allocated, so a
        redirected bind looked that number up in the engine's table, generated
        an empty texture and presented it: the scene never reached the screen
        and every frame was black on device.
        """
        gles = (ROOT / "native/android/gles.h").read_text()
        remapped = set(re.findall(r"^#define\s+(gl\w+)\s+AliceGL_", gles, re.M))
        self.assertIn("glBindTexture", remapped)
        targets = (ROOT / "native/android/targets.c").read_text()
        undefined = set(re.findall(r"^#undef\s+(gl\w+)", targets, re.M))
        # These adapt their arguments and never own a name, so the pass keeps
        # the shim versions for the RGB readback and the index narrowing.
        adapting = {"glReadPixels", "glDrawElements", "glClearDepth", "glDepthRange"}
        body = "\n".join(line.split("//")[0] for line in targets.splitlines())
        for name in sorted(remapped - adapting):
            if re.search(r"\b%s\b" % name, body):
                self.assertIn(name, undefined,
                              "%s reaches the shim in targets.c; #undef it" % name)
        # Binding the scene behind the shim's back means the shim has to be
        # told to rebind before the renderer draws again, and the renderer does
        # skip binds it thinks are already current.
        self.assertIn("AliceGL_RestoreTexture();", targets)
        self.assertIn("void AliceGL_RestoreTexture(void);", gles)
        self.assertIn("void AliceGL_RestoreTexture(void) {",
                      (ROOT / "native/android/gl.c").read_text())

    def test_extension_pointers_have_definitions(self):
        """The five ARB/EXT pointers are defined by the renderer itself."""
        upstream = ROOT / ".local" / "upstream" / "src"
        if not upstream.exists():
            self.skipTest("pinned upstream source is not present")
        init = (upstream / "renderer" / "tr_init.c").read_text("latin1")
        for name in ("qglMultiTexCoord2fARB", "qglActiveTextureARB",
                     "qglClientActiveTextureARB", "qglLockArraysEXT",
                     "qglUnlockArraysEXT", "qglTextureEnvCombineExists"):
            self.assertIn(name, init)
        video = (ROOT / "native" / "android" / "video.c").read_text()
        for name in ("qglMultiTexCoord2fARB", "qglActiveTextureARB",
                     "qglClientActiveTextureARB"):
            self.assertIn(name, video)


ES2 = """
glActiveTexture glAttachShader glBindAttribLocation glBindBuffer
glBindFramebuffer glBindRenderbuffer glBindTexture glBlendColor
glBlendEquation glBlendFunc glBufferData glBufferSubData
glCheckFramebufferStatus glClear glClearColor glClearDepthf glClearStencil
glColorMask glCompileShader glCompressedTexImage2D glCompressedTexSubImage2D
glCopyTexImage2D glCopyTexSubImage2D glCreateProgram glCreateShader glCullFace
glDeleteBuffers glDeleteFramebuffers glDeleteProgram glDeleteRenderbuffers
glDeleteShader glDeleteTextures glDepthFunc glDepthMask glDepthRangef
glDetachShader glDisable glDisableVertexAttribArray glDrawArrays glDrawElements
glEnable glEnableVertexAttribArray glFinish glFlush glFramebufferRenderbuffer
glFramebufferTexture2D glFrontFace glGenBuffers glGenFramebuffers
glGenRenderbuffers glGenTextures glGenerateMipmap glGetActiveAttrib
glGetActiveUniform glGetAttachedShaders glGetAttribLocation glGetBooleanv
glGetBufferParameteriv glGetError glGetFloatv
glGetFramebufferAttachmentParameteriv glGetIntegerv glGetProgramInfoLog
glGetProgramiv glGetRenderbufferParameteriv glGetShaderInfoLog
glGetShaderPrecisionFormat glGetShaderSource glGetShaderiv glGetString
glGetTexParameterfv glGetTexParameteriv glGetUniformLocation glGetUniformfv
glGetUniformiv glGetVertexAttribfv glGetVertexAttribiv glHint glIsBuffer
glIsEnabled glIsFramebuffer glIsProgram glIsRenderbuffer glIsShader glIsTexture
glLineWidth glLinkProgram glPixelStorei glPolygonOffset glReadPixels
glReleaseShaderCompiler glRenderbufferStorage glSampleCoverage glScissor
glShaderSource glStencilFunc glStencilFuncSeparate glStencilMask
glStencilMaskSeparate glStencilOp glStencilOpSeparate glTexImage2D
glTexParameterf glTexParameterfv glTexParameteri glTexParameteriv
glTexSubImage2D glUniform1f glUniform1fv glUniform1i glUniform1iv glUniform2f
glUniform2fv glUniform2i glUniform2iv glUniform3f glUniform3fv glUniform3i
glUniform3iv glUniform4f glUniform4fv glUniform4i glUniform4iv
glUniformMatrix2fv glUniformMatrix3fv glUniformMatrix4fv glUseProgram
glValidateProgram glVertexAttrib1f glVertexAttrib1fv glVertexAttrib2f
glVertexAttrib2fv glVertexAttrib3f glVertexAttrib3fv glVertexAttrib4f
glVertexAttrib4fv glVertexAttribPointer glViewport
"""


if __name__ == "__main__":
    unittest.main()
