#pragma once
// On-screen controls for the Android port.
//
// The overlay itself is drawn by the activity (Canvas), but every decision
// that affects gameplay lives here: which control owns a pointer, how a drag
// becomes a stick axis, when a tap becomes a quicksave, and what the editor
// changes. Keeping this native means the same rules run at 60 Hz without a
// per-event JNI round trip beyond the coordinates themselves, and the pad
// state reaches the engine through the same SDL virtual joystick the port
// already uses for scripted controllers.
//
// Coordinates are drawable pixels. The layout stores fractions, so rotation
// and split screen only need AliceTouchResize().

#include <stdbool.h>
#include <stddef.h>
#include "touch_layout.h"

enum { TOUCH_SNAPSHOT_HEADER = 10, TOUCH_SNAPSHOT_STRIDE = 8 };

void AliceTouchInit(void);
void AliceTouchShutdown(void);
void AliceTouchRegister(void);

// Drawable size changed (rotation, split screen, cutout inset).
void AliceTouchResize(int width, int height);
// action: 0 down, 1 move, 2 up, 3 cancel-all. Pointer ids are 0 to 9.
void AliceTouchEvent(int action, int pointer, float x, float y);
void AliceTouchFrame(void);
void AliceTouchReleaseAll(void);

// Layout access for the launcher and the editor.
int AliceTouchSnapshot(float *out, int capacity);
bool AliceTouchGetLayout(char *out, size_t size);
bool AliceTouchSetLayout(const char *text);
void AliceTouchPreset(int preset);
bool AliceTouchEditing(void);
void AliceTouchEditBegin(void);
bool AliceTouchEditPick(float x, float y);
bool AliceTouchEditDrag(float dx, float dy);
bool AliceTouchEditScale(float factor);
bool AliceTouchEditOpacity(float opacity);
bool AliceTouchEditReset(void);
void AliceTouchEditEnd(void);
int AliceTouchSelected(void);
// Safe-area insets in pixels, applied to the editor's clamping.
void AliceTouchInsets(int left, int top, int right, int bottom);
// Frame budget and quality reporting for the overlay's diagnostics panel.
void AliceTouchQualityChanged(int tier, float render_scale);
void AliceTouchFrameStats(float frame_ms, float average_ms);
float AliceTouchRenderScale(void);
int AliceTouchQualityTier(void);
float AliceTouchFrameTime(void);
