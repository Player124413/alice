// The Android build has no hardware gamma table and GLES 2.0 cannot sample
// the back buffer before it is swapped. The recovered 256-entry ramp is
// therefore applied in two places the platform can support: the resolve pass
// in targets.c (so the display matches Settings → Video) and, for captures and
// save thumbnails, on the CPU while the RGB pixels are already being copied.
#include "tr_local.h"
#include "host.h"
#include "window_gamma.h"

static struct {
    byte table[256][3];
    unsigned version;
    bool identity;
} tone = {.identity = true};

bool AliceGammaIdentity(void) { return tone.identity; }
unsigned AliceGammaVersion(void) { return tone.version; }
const byte *AliceGammaTable(void) { return &tone.table[0][0]; }

bool WindowGamma_Init(void) {
    for (int i = 0; i < 256; ++i) {
        tone.table[i][0] = (byte)i;
        tone.table[i][1] = (byte)i;
        tone.table[i][2] = (byte)i;
    }
    tone.identity = true;
    tone.version = 1;
    return false;  // No display calibration is read or written on Android.
}

void WindowGamma_Shutdown(void) { memset(&tone, 0, sizeof(tone)); }

void GLimp_SetGamma(unsigned char red[256], unsigned char green[256], unsigned char blue[256]) {
    bool identity = true;
    for (int i = 0; i < 256; ++i) {
        tone.table[i][0] = red[i];
        tone.table[i][1] = green[i];
        tone.table[i][2] = blue[i];
        if (red[i] != i || green[i] != i || blue[i] != i) identity = false;
    }
    tone.identity = identity;
    ++tone.version;
}

void WindowGamma_Begin(void) {}

// Captures read the presented frame after the resolve pass has already
// applied the ramp. Only the direct path (scale 1 and identity off) needs the
// CPU pass, and targets.c forces the resolve pass in exactly that case, so
// this stays a safety net for readbacks that bypass it.
void WindowGamma_ReadRGB(unsigned char *pixels, int width, int height) {
    if (tone.identity) return;
    for (int i = 0; i < width * height; ++i, pixels += 3)
        for (int c = 0; c < 3; ++c) pixels[c] = tone.table[pixels[c]][c];
}

void WindowGamma_Present(void) {}
