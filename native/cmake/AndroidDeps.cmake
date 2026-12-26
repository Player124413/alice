# Android dependencies: the same pinned SDL releases as the desktop and web
# builds. SDL itself is shared because SDLActivity loads it by name before the
# app library; SDL3_mixer stays static inside libalice.so so the APK ships one
# audio mixer instead of another loadable object.
set(ALICE_SDL_ARCHIVES "" CACHE PATH "Offline directory with the two upstream release tarballs")

include(FetchContent)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()
function(alice_android_release name repo version sha)
  set(file "${name}-${version}.tar.gz")
  if(ALICE_SDL_ARCHIVES)
    set(url "${ALICE_SDL_ARCHIVES}/${file}")
  else()
    set(url "https://github.com/libsdl-org/${repo}/releases/download/release-${version}/${file}")
  endif()
  FetchContent_Declare(${name} URL "${url}" URL_HASH "SHA256=${sha}" TLS_VERIFY ON)
endfunction()
alice_android_release(SDL3 SDL 3.4.18 9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3)
alice_android_release(SDL3_mixer SDL_mixer 3.2.4 182a07c745375e113dc740d43964ff21b0be29f29f59876c4dbc4db3d32f6901)

set(SDL_SHARED ON)
set(SDL_STATIC OFF)
set(SDL_TEST_LIBRARY OFF)
set(SDL_TESTS OFF)
set(SDL_EXAMPLES OFF)
set(SDL_INSTALL OFF)
set(SDL_DISABLE_INSTALL ON)

set(BUILD_SHARED_LIBS OFF)
set(SDLMIXER_INSTALL OFF)
set(SDLMIXER_TESTS OFF)
set(SDLMIXER_EXAMPLES OFF)
set(SDLMIXER_DEPS_SHARED OFF)
foreach(codec IN ITEMS AIFF AU VOC FLAC GME MOD MIDI OPUS MP3_MPG123
                       VORBIS_STB VORBIS_VORBISFILE VORBIS_TREMOR WAVPACK)
  set(SDLMIXER_${codec} OFF)
endforeach()
set(SDLMIXER_MP3 ON)
set(SDLMIXER_MP3_DRMP3 ON)
set(SDLMIXER_WAVE ON)

FetchContent_MakeAvailable(SDL3 SDL3_mixer)
