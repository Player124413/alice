#pragma once
#include <stdbool.h>

// Use the renderer's original 256-entry ramps, confined to the SDL drawable.
bool WindowGamma_Init(void);
void WindowGamma_Shutdown(void);
void WindowGamma_Begin(void);
void WindowGamma_Present(void);
void WindowGamma_ReadRGB(unsigned char *pixels, int width, int height);
#ifdef __ANDROID__
// The mobile backend applies the same ramp in its resolve shader, so the
// present pass needs the table and a version to know when to re-upload it.
bool AliceGammaIdentity(void);
unsigned AliceGammaVersion(void);
const unsigned char *AliceGammaTable(void);
#endif
