// Android platform services that the shared SDL host asks for: where the two
// game modules live inside the APK, and the small amount of boot configuration
// the mobile runtime needs before the engine starts.
//
// Everything else (files, timing, pacing, events, audio) comes from the same
// host code the desktop builds use, so gameplay, saves and the campaign
// behave identically.
//
// This file also owns the device-side diagnostics. A phone has no terminal:
// stdout goes to logcat, which the player cannot read, and a native fault ends
// the process with no chance to explain itself. So the console is mirrored into
// a capped log, a fatal error writes the reason together with the tail of that
// log, and the fault signals write the same file from a signal handler. The
// launcher offers the result on the next start.
#include "q_shared.h"
#include "qcommon.h"
#include "host.h"
#include <SDL3/SDL.h>

#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <unwind.h>
#include <unistd.h>

// Set from the hidden --library-dir switch that AliceActivity passes through
// SDLActivity.getArguments(). Android extracts or maps the shared objects in
// the APK's native library directory, and only that directory is guaranteed
// to be linkable by absolute path.
static char library_dir[1024];
// The profile directory is writable and survives updates, which makes it the
// right place for a crash report the launcher can offer to share.
static char profile_dir[1024];
static char crash_path[1200];
static char log_path[1200];

// The last console output, in a ring, so a fatal error can show what the
// engine was doing when it stopped.
#define LOG_RING (32 * 1024)
#define LOG_LIMIT (4 * 1024 * 1024)
static char ring[LOG_RING];
static size_t ring_start;
static size_t ring_used;
static int log_fd = -1;
static long log_written;

void AliceAndroidSetLibraryDir(const char *dir) {
    if (!dir) return;
    SDL_strlcpy(library_dir, dir, sizeof(library_dir));
}

static void log_open(void) {
    if (!log_path[0]) return;
    int fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND, 0600);
    if (fd < 0) return;
    if (log_fd >= 0) close(log_fd);
    log_fd = fd;
    log_written = (long)lseek(log_fd, 0, SEEK_END);
    // Native libraries explain themselves on stdout and stderr: SDL asserts,
    // libc++'s "terminating with uncaught exception" line, gl4es' banner, the
    // driver's own complaints. None of that reaches the engine console, and a
    // phone's logcat is unreadable without a cable, so both streams go into the
    // same file the launcher can copy - and into the report a crash writes.
    dup2(log_fd, STDOUT_FILENO);
    dup2(log_fd, STDERR_FILENO);
}

void AliceAndroidSetProfileDir(const char *dir) {
    if (!dir) return;
    SDL_strlcpy(profile_dir, dir, sizeof(profile_dir));
    if (SDL_snprintf(crash_path, sizeof(crash_path), "%s/crash.txt", profile_dir)
        >= (int)sizeof(crash_path))
        crash_path[0] = 0;
    if (SDL_snprintf(log_path, sizeof(log_path), "%s/alice.log", profile_dir)
        >= (int)sizeof(log_path))
        log_path[0] = 0;
    log_open();
}

void AliceAndroidLibraryPath(const char *name, char *path, size_t size) {
    if (library_dir[0])
        SDL_snprintf(path, size, "%s/%s", library_dir, name);
    else
        SDL_strlcpy(path, name, size);  // Fall back to the dynamic linker search path.
}

// ---------------------------------------------------------------- console log

static void ring_put(const char *text, size_t length) {
    for (size_t i = 0; i < length; ++i) {
        ring[(ring_start + ring_used) % LOG_RING] = text[i];
        if (ring_used < LOG_RING) {
            ++ring_used;
        } else {
            ring_start = (ring_start + 1) % LOG_RING;
        }
    }
}

/** Mirrors everything the engine prints into the ring and the log file. */
void AliceAndroidLog(const char *text) {
    if (!text || !*text) return;
    size_t length = SDL_strlen(text);
    if (length > LOG_RING) {
        text += length - LOG_RING;
        length = LOG_RING;
    }
    ring_put(text, length);
    if (!log_path[0]) return;
    if (log_fd < 0) log_open();
    if (log_fd < 0) return;
    ssize_t ignored = write(log_fd, text, length);
    (void)ignored;
    log_written += (long)length;
    if (log_written > LOG_LIMIT) {
        // Start a fresh file instead of growing without bound; the previous
        // run's messages are not needed once the player has moved on.
        close(log_fd);
        log_fd = -1;
        log_open();
    }
}

void AliceAndroidCrash(const char *message) {
    if (!crash_path[0] || !message) return;
    SDL_IOStream *file = SDL_IOFromFile(crash_path, "wb");
    if (!file) return;
    SDL_WriteIO(file, message, SDL_strlen(message));
    static const char divider[] = "\n\n--- engine output ---\n";
    SDL_WriteIO(file, divider, sizeof(divider) - 1);
    // Written in ring order, oldest first, in at most two pieces.
    size_t first = ring_start + ring_used <= LOG_RING ? ring_used : LOG_RING - ring_start;
    SDL_WriteIO(file, ring + ring_start, first);
    if (first < ring_used) SDL_WriteIO(file, ring, ring_used - first);
    static const char end[] = "\n--- end ---\n";
    SDL_WriteIO(file, end, sizeof(end) - 1);
    SDL_CloseIO(file);
    ring_used = 0;
    ring_start = 0;
}

// ------------------------------------------------------------ fault handling

// Everything below runs inside a signal handler: no allocation, no stdio, no
// SDL. Only open/write/close and a hand-rolled number formatter.

static size_t put_text(char *out, size_t at, const char *text) {
    while (*text) out[at++] = *text++;
    return at;
}

static size_t put_unsigned(char *out, size_t at, unsigned long value, int base) {
    char digits[24];
    int count = 0;
    do {
        digits[count++] = "0123456789abcdef"[value % (unsigned)base];
        value /= (unsigned)base;
    } while (value);
    while (count) out[at++] = digits[--count];
    return at;
}

// A signal number and an address say nothing about where the process died.
// The unwinder is the only thing available inside a handler that names the
// frame, and dladdr turns a return address into a symbol when the library kept
// its dynamic symbols. Both are called on the crashing thread, so the trace is
// exactly the stack that faulted.
typedef struct {
    char *out;
    size_t at, size;
    int frames;
} alice_trace_t;

static _Unwind_Reason_Code alice_unwind_frame(struct _Unwind_Context *context, void *argument) {
    alice_trace_t *trace = (alice_trace_t *)argument;
    if (trace->frames >= 24 || trace->at + 96 >= trace->size) return _URC_END_OF_STACK;
    uintptr_t address = (uintptr_t)_Unwind_GetIP(context);
    if (!address) return _URC_NO_REASON;
    ++trace->frames;
    trace->at = put_text(trace->out, trace->at, "\n  #");
    trace->at = put_unsigned(trace->out, trace->at, (unsigned long)(trace->frames - 1), 10);
    trace->at = put_text(trace->out, trace->at, " 0x");
    trace->at = put_unsigned(trace->out, trace->at, (unsigned long)address, 16);
    Dl_info info;
    if (dladdr((void *)address, &info) && info.dli_sname) {
        trace->at = put_text(trace->out, trace->at, " ");
        trace->at = put_text(trace->out, trace->at, info.dli_sname);
        if (info.dli_fname) {
            const char *base = info.dli_fname;
            for (const char *p = base; *p; ++p) if (*p == '/') base = p + 1;
            trace->at = put_text(trace->out, trace->at, " (");
            trace->at = put_text(trace->out, trace->at, base);
            // The offset identifies the frame even when the symbol is hidden by
            // -fvisibility or removed by stripping, which is the case for every
            // library this port ships.
            trace->at = put_text(trace->out, trace->at, " +0x");
            trace->at = put_unsigned(trace->out, trace->at,
                                     (unsigned long)(address - (uintptr_t)info.dli_fbase), 16);
            trace->at = put_text(trace->out, trace->at, ")");
        }
    }
    return _URC_NO_REASON;
}

static size_t alice_put_trace(char *out, size_t at, size_t size) {
    alice_trace_t trace = {out, at, size, 0};
    _Unwind_Backtrace(alice_unwind_frame, &trace);
    return trace.at;
}

static const char *signal_name(int sig) {
    switch (sig) {
        case SIGSEGV: return "SIGSEGV";
        case SIGBUS: return "SIGBUS";
        case SIGILL: return "SIGILL";
        case SIGFPE: return "SIGFPE";
        case SIGABRT: return "SIGABRT";
        default: return "signal";
    }
}

static void fault_handler(int sig, siginfo_t *info, void *context) {
    (void)context;
    if (crash_path[0]) {
        int fd = open(crash_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (fd >= 0) {
            char header[192];
            size_t at = 0;
            at = put_text(header, at, "Fatal ");
            at = put_text(header, at, signal_name(sig));
            at = put_text(header, at, " (");
            at = put_unsigned(header, at, (unsigned long)sig, 10);
            at = put_text(header, at, ")");
            if (info) {
                at = put_text(header, at, " at address 0x");
                at = put_unsigned(header, at, (unsigned long)(size_t)info->si_addr, 16);
            }
            at = put_text(header, at, "\n\n--- stack ---");
            // Frames first: the console tail is the bulky part and the trace is
            // the part that names the frame which died.
            char trace[4096];
            size_t traced = alice_put_trace(trace, 0, sizeof(trace));
            ssize_t ignored = write(fd, header, at);
            ignored = write(fd, trace, traced);
            static const char divider[] = "\n\n--- engine output ---\n";
            ignored = write(fd, divider, sizeof(divider) - 1);
            (void)ignored;
            size_t first = ring_start + ring_used <= LOG_RING ? ring_used : LOG_RING - ring_start;
            if (first) {
                ignored = write(fd, ring + ring_start, first);
                if (first < ring_used) ignored = write(fd, ring, ring_used - first);
            }
            // stdout and stderr are redirected into alice.log, which is where
            // SDL, libc++ and gl4es say what went wrong before the abort. The
            // engine ring above only holds what the engine itself printed.
            static const char native[] = "\n--- native output ---\n";
            ignored = write(fd, native, sizeof(native) - 1);
            if (log_path[0]) {
                int tail = open(log_path, O_RDONLY);
                if (tail >= 0) {
                    char chunk[8192];
                    off_t size = lseek(tail, 0, SEEK_END);
                    if (size > (off_t)sizeof(chunk)) lseek(tail, size - (off_t)sizeof(chunk), SEEK_SET);
                    else lseek(tail, 0, SEEK_SET);
                    ssize_t read_bytes;
                    while ((read_bytes = read(tail, chunk, sizeof(chunk))) > 0)
                        ignored = write(fd, chunk, (size_t)read_bytes);
                    close(tail);
                }
            }
            static const char end[] = "\n--- end ---\n";
            ignored = write(fd, end, sizeof(end) - 1);
            close(fd);
        }
    }
    // Let the default handler produce the usual tombstone and process death.
    signal(sig, SIG_DFL);
    raise(sig);
}

void AliceAndroidInstallFaultHandlers(void) {
    static bool installed;
    if (installed) return;
    installed = true;
    struct sigaction action;
    SDL_memset(&action, 0, sizeof(action));
    action.sa_sigaction = fault_handler;
    action.sa_flags = SA_SIGINFO | SA_RESETHAND;
    sigemptyset(&action.sa_mask);
    int signals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
    for (size_t i = 0; i < SDL_arraysize(signals); ++i) sigaction(signals[i], &action, NULL);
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
    AliceAndroidInstallFaultHandlers();
}

