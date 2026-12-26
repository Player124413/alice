# Android host: one OpenGL ES 2.0 window, the same engine and both game
# modules, the on-screen controls and the frame-budget governor.
#
# The game and client modules stay separate shared objects like every other
# build, so a level change still loads and unloads module state exactly as the
# campaign recordings expect. They are resolved from the APK's native library
# directory, which AliceActivity passes as --library-dir.

set(ANDROID_MIN_API 21)

# Fixed-function backend. "shim" is the port's own ES 2.0 mapping in
# android/gl.c; "gl4es" compiles gl4es instead (native/cmake/Gl4es.cmake), which
# carries the whole OpenGL 1.5 pipeline. Both draw the same renderer; see
# DEVELOPING.md for which one to reach for.
set(ALICE_GL_BACKEND "shim" CACHE STRING "Android fixed-function GL backend: shim or gl4es")
set_property(CACHE ALICE_GL_BACKEND PROPERTY STRINGS shim gl4es)
set(ALICE_ANDROID_ABIS "armeabi-v7a;arm64-v8a;x86;x86_64" CACHE STRING
    "ABIs to build when invoked through Gradle")

# The port's own Settings layout include (native/port/settings.inc) uses
# lambdas, auto and std::vector, which the desktop build gets away with as GNU
# extensions in C++98 mode. The NDK's Clang rejects them, so build the four
# targets that contain C++ with real C++11. That is the smallest standard that
# covers the port code; it still accepts the register and throw() forms the
# recovered sources use, unlike C++17.
foreach(target IN ITEMS engine game client alice)
  set_target_properties(${target} PROPERTIES
    CXX_STANDARD 11
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS ON)
endforeach()

# The NDK turns -Wformat-security into an error for every translation unit.
# The recovered sources are clean after overlays/port/41-format-strings.patch,
# but a helper that forwards a buffer into a printf-family call is common in
# this codebase's lineage; keep it a warning instead of a build failure.
add_compile_options(-Wno-error=format-security)

# 32-bit ABIs need large-file support for installations larger than 2 GiB and
# the rest of the port assumes 64-bit file offsets anyway.
add_compile_definitions(_FILE_OFFSET_BITS=64 _LARGEFILE_SOURCE)

target_sources(alice PRIVATE
  android/platform.c
  android/video.c
  android/gamma.c
  android/touch.c
  android/touch_layout.c
  android/quality.c
  android/quality_engine.c
  android/alice_android.c)
if(ALICE_GL_BACKEND STREQUAL "gl4es")
  include(cmake/Gl4es.cmake)
  target_sources(alice PRIVATE android/targets_direct.c)
  target_link_libraries(alice PRIVATE GL)
  target_include_directories(alice PRIVATE android ${gl4es_SOURCE_DIR}/include)
  target_compile_definitions(alice PRIVATE ALICE_GL4ES)
  # The renderer lives in the engine object library and its generated bindings
  # include gles.h, so the backend choice has to reach that target as well.
  target_compile_definitions(engine PRIVATE ALICE_GL4ES)
  target_compile_definitions(game PRIVATE ALICE_GL4ES)
  target_compile_definitions(client PRIVATE ALICE_GL4ES)
  message(STATUS "Alice Android GL backend: gl4es ${ALICE_GL4ES_REV}")
else()
  target_sources(alice PRIVATE android/targets.c android/gl.c)
  message(STATUS "Alice Android GL backend: the port's ES 2.0 shim")
endif()
target_include_directories(alice PRIVATE android)
# The renderer lives in the engine object library and includes the generated
# qgl.h, which now points at gles.h; the shim's header has to be visible to
# that target as well.
target_include_directories(engine PUBLIC android)
target_compile_definitions(alice PRIVATE
  GAME_MODULE="libgame.so"
  CLIENT_MODULE="libclient.so")
target_link_libraries(alice PRIVATE GLESv2 GLESv1_CM log android m dl)
set_target_properties(alice PROPERTIES OUTPUT_NAME alice)
add_dependencies(alice game client)

# The recovered engine keeps its own globals per module and the host loads
# both, so nothing may be merged into one image.
foreach(target IN ITEMS game client engine alice)
  # Unwind tables are what the crash reporter walks to name the failing frame,
  # and they cost a few percent of code size; every Android target gets them so
  # a trace does not stop at the boundary of the library that faulted.
  target_compile_options(${target} PRIVATE -fno-strict-aliasing -funwind-tables)
endforeach()

# 16 KiB pages are required for Android 15+ devices with 16 KiB kernels. NDK
# r28 links this by default; keep it explicit for older toolchains.
foreach(target IN ITEMS game client alice)
  target_link_options(${target} PRIVATE -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384)
endforeach()

# Nothing in the test suite runs on the device; the host build covers the
# arithmetic, and tools/android_test.sh covers the touch layout and governor.
if(NOT ANDROID_ABI STREQUAL "")
  message(STATUS "Alice Android ABI: ${ANDROID_ABI} (API ${ANDROID_PLATFORM_LEVEL})")
endif()
