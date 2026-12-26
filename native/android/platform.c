// Android platform services that the shared SDL host asks for: where the two
// game modules live inside the APK, and the small amount of boot configuration
// the mobile runtime needs before the engine starts.
//
// Everything else (files, timing, pacing, events, audio) comes from the same
// host code the desktop builds use, so gameplay, saves and the campaign
// behave identically.
#include "q_shared.h"
#include "qcommon.h"
#include "host.h"
#include <SDL3/SDL.h>

// Set from the hidden --library-dir switch that AliceActivity passes through
// SDLActivity.getArguments(). Android extracts or maps the shared objects in
// the APK's native library directory, and only that directory is guaranteed
// to be linkable by absolute path.
static char library_dir[1024];
// The profile directory is writable and survives updates, which makes it the
// right place for a crash report the launcher can offer to share.
static char profile_dir[1024];

void AliceAndroidSetLibraryDir(const char *dir) {
    if (!dir) return;
    SDL_strlcpy(library_dir, dir, sizeof(library_dir));
}

void AliceAndroidSetProfileDir(const char *dir) {
    if (!dir) return;
    SDL_strlcpy(profile_dir, dir, sizeof(profile_dir));
}

void AliceAndroidLibraryPath(const char *name, char *path, size_t size) {
    if (library_dir[0])
        SDL_snprintf(path, size, "%s/%s", library_dir, name);
    else
        SDL_strlcpy(path, name, size);  // Fall back to the dynamic linker search path.
}

void AliceAndroidHints(void) {
    // A phone wakes up with a fresh surface; keep the engine from assuming
    // desktop focus rules, and let audio keep running while a system dialog
    // holds the focus (the engine pauses gameplay through its own pause key).
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    // Block the native thread while the activity is paused: the drawable is
    // gone at that point, and this is also what stops the game from burning
    // battery in the background.
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "1");
    // Trap the system back gesture and deliver it as Escape, so it opens the
    // pause menu instead of killing the process mid-level.
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    // Name the stream so recording and volume screens show the game rather
    // than the app's package name.
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_NAME, "Alice");
    // Touch and keyboard both feed the game; the overlay handles gestures.
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
}

void AliceAndroidCrash(const char *message) {
    if (!profile_dir[0] || !message) return;
    char path[1200];
    if (SDL_snprintf(path, sizeof(path), "%s/crash.txt", profile_dir) >= (int)sizeof(path)) return;
    SDL_IOStream *file = SDL_IOFromFile(path, "wb");
    if (!file) return;
    SDL_WriteIO(file, message, SDL_strlen(message));
    SDL_CloseIO(file);
}
