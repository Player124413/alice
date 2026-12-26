# gl4es: the fixed-function OpenGL 1.x the recovered renderer was written
# against, translated to OpenGL ES 2.0 by a library that has shipped in a lot
# of Android ports.
#
# The port normally uses its own shim (native/android/gl.c), which covers the
# exact subset the renderer touches. This backend exists because the shim is the
# one part of the port that cannot be exercised on the build machine: it is
# written against the ES 2.0 specification and runs against one phone's driver
# at a time. A screen that stays black with the shim and works with gl4es is
# therefore evidence about the driver, not just about the shim, and the reverse
# is equally useful.
#
# Build it with -DALICE_GL_BACKEND=gl4es. It is a static library because the
# app process already carries the driver's own libGLESv2: a second shared GL
# would fight it for the EGL context.

set(ALICE_GL4ES_REV "afa2a3466a91b6e84c284e95e7586107c4cbd869" CACHE STRING
    "Pinned gl4es commit")
set(ALICE_GL4ES_SHA256 "9d8d32f7e7b985d13d9c0aa6c3b51cd62383d935c514ce0a2bf2996caea14226"
    CACHE STRING "SHA256 of that commit's archive")
set(ALICE_GL4ES_ARCHIVE "" CACHE PATH
    "Offline directory holding gl4es-<rev>.tar.gz")

include(FetchContent)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

set(gl4es_file "gl4es-${ALICE_GL4ES_REV}.tar.gz")
if(ALICE_GL4ES_ARCHIVE)
  set(gl4es_url "${ALICE_GL4ES_ARCHIVE}/${gl4es_file}")
else()
  set(gl4es_url "https://github.com/ptitSeb/gl4es/archive/${ALICE_GL4ES_REV}.tar.gz")
endif()
FetchContent_Declare(gl4es
  URL "${gl4es_url}"
  URL_HASH "SHA256=${ALICE_GL4ES_SHA256}"
  TLS_VERIFY ON)

# gl4es knows how to be consumed as a subproject (GL4ES_AS_LIB) and mirrors its
# own ndk-build module with ANDROID: no X11, no GBM, ES 2.0 underneath, static
# output. The loader stays disabled because video.c hands gl4es the entry points
# SDL already resolved, which keeps it out of Android's dlopen namespaces.
set(ANDROID ON)
set(NOX11 ON)
set(NO_GBM ON)
set(NO_LOADER ON)
set(STATICLIB ON)
set(GL4ES_AS_LIB ON)
# A static gl4es is pulled into libalice.so, so its constructor would run when
# the app library loads: before SDL has created a context and before the entry
# points are handed over. video.c calls initialize_gl4es() itself instead.
set(NO_INIT_CONSTRUCTOR ON)
set(DEFAULT_ES 2)
set(BUILD_SHARED_LIBS OFF)
set(USE_ANDROID_LOG OFF)

FetchContent_MakeAvailable(gl4es)

if(NOT TARGET GL)
  message(FATAL_ERROR "gl4es did not create its GL target")
endif()
