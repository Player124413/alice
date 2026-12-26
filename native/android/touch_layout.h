#pragma once
// Touch layout model for the Android port.
//
// The layout is engine free on purpose: the same numbers drive the on-screen
// drawing in Kotlin, the hit testing in touch.c and the editor, and they can
// be checked on the host. Positions are fractions of the drawable, sizes are
// fractions of its short edge, so a layout survives rotation, split screen and
// every screen density without a second calibration pass.
//
// The four presets cover thumbs of different lengths and handedness. Players
// can move, resize and fade any control; the result is saved with the preset
// number TL_PRESET_CUSTOM so later versions keep their own default.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    TL_MOVE = 0,     // analog walk/run stick, also the menu pointer
    TL_LOOK,         // camera pad
    TL_JUMP,         // A: jump, confirm, menu click
    TL_ATTACK,       // right trigger: primary attack
    TL_USE,          // B: use or swim down, back out of menus
    TL_SECONDARY,    // left trigger: secondary attack
    TL_PAUSE,        // Start: pause, resume, skip a scene
    TL_CAT,          // View: call the Cheshire Cat
    TL_PREV_ITEM,    // left shoulder: previous item
    TL_NEXT_ITEM,    // right shoulder: next item
    TL_QUICKSAVE,
    TL_QUICKLOAD,
    TL_COUNT
} tl_control_t;

enum { TL_PRESET_CLASSIC = 0, TL_PRESET_COMPACT, TL_PRESET_THUMB, TL_PRESET_LEFTY, TL_PRESET_CUSTOM };
enum { TL_PRESETS = 4 };

typedef struct {
    float x, y;     // centre, 0 to 1 across the drawable
    float size;     // radius for rings, half-extent for buttons: short edge fraction
    float alpha;    // 0.15 to 1
} tl_slot_t;

typedef struct {
    uint32_t version;
    int preset;
    float opacity;  // multiplier applied to every slot's alpha
    tl_slot_t slot[TL_COUNT];
} tl_layout_t;

// Build one of the four presets. Unknown numbers fall back to classic.
void tl_defaults(tl_layout_t *layout, int preset);
bool tl_valid_preset(int preset);
const char *tl_control_key(int control);
const char *tl_control_label(int control);
// Which preset a hand-edited layout should report, and whether it still
// matches its preset exactly.
int tl_detect_preset(const tl_layout_t *layout);

// Pixel-space hit testing. Controls are visited from the topmost (drawn last)
// to the bottom, and the stick and look pad also accept touches anywhere in
// their half of the screen so a thumb never has to find a ring first.
int tl_hit_test(const tl_layout_t *layout, float x, float y, float width, float height);
float tl_zone_radius(const tl_layout_t *layout, int control, float width, float height);

// Editor operations. All of them keep the control inside the safe area.
bool tl_move_by(tl_layout_t *layout, int control, float dx, float dy,
                float width, float height, float safe[4]);
bool tl_scale_by(tl_layout_t *layout, int control, float factor,
                 float width, float height);
bool tl_set_opacity(tl_layout_t *layout, float opacity);
// Safe area is left, top, right, bottom as fractions of the drawable.
// Width and height keep the per-axis radius correct for the aspect in use.
void tl_clamp_all(tl_layout_t *layout, float safe[4], float width, float height);

// Layout files are short, ordered and human readable so a profile can be
// inspected, diffed and shared. Parsing rejects unknown text instead of
// silently falling back to defaults.
size_t tl_serialize(const tl_layout_t *layout, char *out, size_t size);
bool tl_parse(tl_layout_t *layout, const char *text);

// Radial dead zone with magnitude restoration, then a mild expo curve for
// fine aiming. Values are -1 to 1 on each axis.
void tl_stick(float dx, float dy, float deadzone, float expo,
              float *out_x, float *out_y);
