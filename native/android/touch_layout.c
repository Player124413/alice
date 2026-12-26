#include "touch_layout.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LAYOUT_VERSION 1u
#define MIN_SIZE 0.035f
#define MAX_SIZE 0.30f
#define MARGIN 0.03f

static const char *const keys[TL_COUNT] = {
    "move", "look", "jump", "attack", "use", "secondary", "pause", "cat",
    "prev", "next", "qsave", "qload",
};

static const char *const labels[TL_COUNT] = {
    "Move", "Look", "Jump", "Attack", "Use", "Alt fire", "Pause", "Cat",
    "Item -", "Item +", "Save", "Load",
};

const char *tl_control_key(int control) {
    if (control < 0 || control >= TL_COUNT) return "";
    return keys[control];
}

const char *tl_control_label(int control) {
    if (control < 0 || control >= TL_COUNT) return "";
    return labels[control];
}

bool tl_valid_preset(int preset) { return preset >= 0 && preset <= TL_PRESETS; }

typedef struct {
    float x, y, size, alpha;
} default_slot_t;

// Classic: the layout the tutorials use. Rings in the bottom corners and a
// four-button arc where a right thumb lands, with the menu pair above them.
static const default_slot_t classic[TL_COUNT] = {
    [TL_MOVE] = {0.150f, 0.760f, 0.190f, 0.90f},
    [TL_LOOK] = {0.850f, 0.760f, 0.190f, 0.90f},
    [TL_JUMP] = {0.900f, 0.430f, 0.070f, 1.00f},
    [TL_ATTACK] = {0.775f, 0.560f, 0.075f, 1.00f},
    [TL_USE] = {0.930f, 0.585f, 0.058f, 1.00f},
    [TL_SECONDARY] = {0.790f, 0.330f, 0.058f, 1.00f},
    [TL_PAUSE] = {0.945f, 0.085f, 0.038f, 0.85f},
    [TL_CAT] = {0.855f, 0.085f, 0.038f, 0.85f},
    [TL_PREV_ITEM] = {0.700f, 0.140f, 0.040f, 0.85f},
    [TL_NEXT_ITEM] = {0.780f, 0.140f, 0.040f, 0.85f},
    [TL_QUICKSAVE] = {0.640f, 0.330f, 0.036f, 0.60f},
    [TL_QUICKLOAD] = {0.640f, 0.420f, 0.036f, 0.60f},
};

// Compact: smaller rings for small phones and landscape foldables, buttons
// pulled towards the corner so the crosshair stays clear.
static const default_slot_t compact[TL_COUNT] = {
    [TL_MOVE] = {0.165f, 0.780f, 0.160f, 0.85f},
    [TL_LOOK] = {0.835f, 0.780f, 0.160f, 0.85f},
    [TL_JUMP] = {0.905f, 0.480f, 0.060f, 1.00f},
    [TL_ATTACK] = {0.800f, 0.600f, 0.065f, 1.00f},
    [TL_USE] = {0.940f, 0.630f, 0.052f, 1.00f},
    [TL_SECONDARY] = {0.815f, 0.380f, 0.052f, 1.00f},
    [TL_PAUSE] = {0.950f, 0.090f, 0.036f, 0.80f},
    [TL_CAT] = {0.865f, 0.090f, 0.036f, 0.80f},
    [TL_PREV_ITEM] = {0.715f, 0.130f, 0.036f, 0.80f},
    [TL_NEXT_ITEM] = {0.790f, 0.130f, 0.036f, 0.80f},
    [TL_QUICKSAVE] = {0.660f, 0.380f, 0.036f, 0.55f},
    [TL_QUICKLOAD] = {0.660f, 0.460f, 0.036f, 0.55f},
};

// Thumb: the study layout for one-handed leaning on a phone in a grip, with
// the attack cluster higher and the sticks wider than classic.
static const default_slot_t thumb[TL_COUNT] = {
    [TL_MOVE] = {0.215f, 0.720f, 0.210f, 0.95f},
    [TL_LOOK] = {0.785f, 0.720f, 0.210f, 0.95f},
    [TL_JUMP] = {0.895f, 0.360f, 0.078f, 1.00f},
    [TL_ATTACK] = {0.760f, 0.500f, 0.082f, 1.00f},
    [TL_USE] = {0.930f, 0.520f, 0.064f, 1.00f},
    [TL_SECONDARY] = {0.780f, 0.260f, 0.064f, 1.00f},
    [TL_PAUSE] = {0.955f, 0.075f, 0.040f, 0.90f},
    [TL_CAT] = {0.860f, 0.075f, 0.040f, 0.90f},
    [TL_PREV_ITEM] = {0.690f, 0.120f, 0.042f, 0.90f},
    [TL_NEXT_ITEM] = {0.775f, 0.120f, 0.042f, 0.90f},
    [TL_QUICKSAVE] = {0.620f, 0.260f, 0.036f, 0.60f},
    [TL_QUICKLOAD] = {0.620f, 0.340f, 0.036f, 0.60f},
};

// Lefty: the same arrangement mirrored for a left hand on the camera and a
// right hand on movement, which is how most left-handed players hold a pad.
static const default_slot_t lefty[TL_COUNT] = {
    [TL_MOVE] = {0.805f, 0.760f, 0.190f, 0.90f},
    [TL_LOOK] = {0.195f, 0.760f, 0.190f, 0.90f},
    [TL_JUMP] = {0.100f, 0.430f, 0.070f, 1.00f},
    [TL_ATTACK] = {0.225f, 0.560f, 0.075f, 1.00f},
    [TL_USE] = {0.062f, 0.585f, 0.058f, 1.00f},
    [TL_SECONDARY] = {0.210f, 0.330f, 0.058f, 1.00f},
    [TL_PAUSE] = {0.055f, 0.085f, 0.038f, 0.85f},
    [TL_CAT] = {0.145f, 0.085f, 0.038f, 0.85f},
    [TL_PREV_ITEM] = {0.300f, 0.140f, 0.040f, 0.85f},
    [TL_NEXT_ITEM] = {0.220f, 0.140f, 0.040f, 0.85f},
    [TL_QUICKSAVE] = {0.360f, 0.330f, 0.036f, 0.60f},
    [TL_QUICKLOAD] = {0.360f, 0.420f, 0.036f, 0.60f},
};

static const default_slot_t *preset_slots(int preset) {
    switch (preset) {
    case TL_PRESET_COMPACT: return compact;
    case TL_PRESET_THUMB: return thumb;
    case TL_PRESET_LEFTY: return lefty;
    default: return classic;
    }
}

void tl_defaults(tl_layout_t *layout, int preset) {
    if (!tl_valid_preset(preset) || preset == TL_PRESET_CUSTOM) preset = TL_PRESET_CLASSIC;
    const default_slot_t *slots = preset_slots(preset);
    memset(layout, 0, sizeof(*layout));
    layout->version = LAYOUT_VERSION;
    layout->preset = preset;
    layout->opacity = 1.0f;
    for (int i = 0; i < TL_COUNT; ++i) {
        layout->slot[i].x = slots[i].x;
        layout->slot[i].y = slots[i].y;
        layout->slot[i].size = slots[i].size;
        layout->slot[i].alpha = slots[i].alpha;
    }
}

int tl_detect_preset(const tl_layout_t *layout) {
    for (int preset = 0; preset < TL_PRESETS; ++preset) {
        const default_slot_t *slots = preset_slots(preset);
        bool same = true;
        for (int i = 0; i < TL_COUNT && same; ++i) {
            same = fabsf(layout->slot[i].x - slots[i].x) < 0.002f &&
                   fabsf(layout->slot[i].y - slots[i].y) < 0.002f &&
                   fabsf(layout->slot[i].size - slots[i].size) < 0.002f;
        }
        if (same) return preset;
    }
    return TL_PRESET_CUSTOM;
}

float tl_zone_radius(const tl_layout_t *layout, int control, float width, float height) {
    float short_edge = fminf(width, height);
    float base = layout->slot[control].size * short_edge;
    if (control == TL_MOVE || control == TL_LOOK) return base * 1.15f;
    return base;
}

int tl_hit_test(const tl_layout_t *layout, float x, float y, float width, float height) {
    if (width < 1 || height < 1) return -1;
    float short_edge = fminf(width, height);
    // Topmost first: the button cluster overlaps the look pad zone.
    for (int control = TL_COUNT - 1; control >= 0; --control) {
        const tl_slot_t *slot = &layout->slot[control];
        float cx = slot->x * width, cy = slot->y * height;
        float radius = slot->size * short_edge;
        if (control == TL_MOVE || control == TL_LOOK) {
            // Rings keep a generous grab radius so a thumb that lands a few
            // millimetres off still moves instead of tapping the world.
            if (radius < short_edge * 0.12f) radius = short_edge * 0.12f;
        }
        float dx = x - cx, dy = y - cy;
        if (dx * dx + dy * dy <= radius * radius) return control;
    }
    // Zone fallback: the outer third of each side belongs to its stick, which
    // matches how the thumb naturally rests.
    if (x < width * 0.5f && y > height * 0.35f) return TL_MOVE;
    if (x > width * 0.5f && y > height * 0.35f) return TL_LOOK;
    return -1;
}

static float clampf(float value, float low, float high) {
    return value < low ? low : value > high ? high : value;
}

static void axis_radius(const tl_slot_t *slot, float width, float height,
                        float *rx, float *ry) {
    float short_edge = width > 0 && height > 0 ? fminf(width, height) : 0;
    *rx = short_edge > 0 ? slot->size * short_edge / width : slot->size;
    *ry = short_edge > 0 ? slot->size * short_edge / height : slot->size;
}

void tl_clamp_all(tl_layout_t *layout, float safe[4], float width, float height) {
    for (int control = 0; control < TL_COUNT; ++control) {
        tl_slot_t *slot = &layout->slot[control];
        if (!isfinite(slot->x)) slot->x = 0.5f;
        if (!isfinite(slot->y)) slot->y = 0.5f;
        if (!isfinite(slot->size)) slot->size = 0.08f;
        if (!isfinite(slot->alpha)) slot->alpha = 1.0f;
        slot->size = clampf(slot->size, MIN_SIZE, MAX_SIZE);
        slot->alpha = clampf(slot->alpha, 0.15f, 1.0f);
        float rx, ry;
        axis_radius(slot, width, height, &rx, &ry);
        float low = safe[0] + rx, high = safe[2] - rx;
        float top = safe[1] + ry, bottom = safe[3] - ry;
        slot->x = low <= high ? clampf(slot->x, low, high) : (safe[0] + safe[2]) * 0.5f;
        slot->y = top <= bottom ? clampf(slot->y, top, bottom) : (safe[1] + safe[3]) * 0.5f;
    }
    if (!isfinite(layout->opacity)) layout->opacity = 1.0f;
    layout->opacity = clampf(layout->opacity, 0.2f, 1.0f);
}

bool tl_move_by(tl_layout_t *layout, int control, float dx, float dy,
                float width, float height, float safe[4]) {
    if (control < 0 || control >= TL_COUNT || width < 1 || height < 1) return false;
    tl_layout_t before = *layout;
    layout->slot[control].x += dx / width;
    layout->slot[control].y += dy / height;
    tl_clamp_all(layout, safe, width, height);
    layout->preset = tl_detect_preset(layout);
    return memcmp(&before, layout, sizeof(*layout)) != 0;
}

bool tl_scale_by(tl_layout_t *layout, int control, float factor, float width, float height) {
    if (control < 0 || control >= TL_COUNT || !(factor > 0)) return false;
    tl_slot_t *slot = &layout->slot[control];
    float previous = slot->size;
    slot->size = clampf(slot->size * factor, MIN_SIZE, MAX_SIZE);
    float safe[4] = {0, 0, 1, 1};
    tl_clamp_all(layout, safe, width, height);
    layout->preset = tl_detect_preset(layout);
    return slot->size != previous;
}

bool tl_set_opacity(tl_layout_t *layout, float opacity) {
    if (!isfinite(opacity)) return false;
    float previous = layout->opacity;
    layout->opacity = clampf(opacity, 0.2f, 1.0f);
    return layout->opacity != previous;
}

size_t tl_serialize(const tl_layout_t *layout, char *out, size_t size) {
    if (!out || !size) return 0;
    int written = snprintf(out, size, "v%u preset=%d opacity=%.2f\n", layout->version,
                           layout->preset, layout->opacity);
    if (written < 0) return 0;
    size_t used = (size_t)written;
    for (int control = 0; control < TL_COUNT; ++control) {
        const tl_slot_t *slot = &layout->slot[control];
        if (used + 1 >= size) {
            out[0] = 0;
            return 0;
        }
        written = snprintf(out + used, size - used, "%s %.4f %.4f %.4f %.2f\n",
                           keys[control], slot->x, slot->y, slot->size, slot->alpha);
        if (written < 0) {
            out[0] = 0;
            return 0;
        }
        used += (size_t)written;
    }
    return used;
}

bool tl_parse(tl_layout_t *layout, const char *text) {
    if (!text) return false;
    tl_layout_t parsed;
    memset(&parsed, 0, sizeof(parsed));
    unsigned version = 0;
    int preset = 0;
    float opacity = 1;
    if (sscanf(text, "v%u preset=%d opacity=%f", &version, &preset, &opacity) != 3)
        return false;
    if (version != LAYOUT_VERSION || !tl_valid_preset(preset)) return false;
    if (!isfinite(opacity) || opacity < 0.2f || opacity > 1.0f) return false;
    parsed.version = version;
    parsed.preset = preset;
    parsed.opacity = opacity;

    bool seen[TL_COUNT] = {false};
    const char *line = strchr(text, '\n');
    while (line) {
        ++line;
        if (!*line) break;
        char name[16] = "";
        float x = 0, y = 0, size = 0, alpha = 0;
        if (sscanf(line, "%15s %f %f %f %f", name, &x, &y, &size, &alpha) != 5) {
            line = strchr(line, '\n');
            continue;
        }
        int control = -1;
        for (int i = 0; i < TL_COUNT; ++i)
            if (!strcmp(name, keys[i])) control = i;
        if (control < 0 || seen[control]) return false;
        if (!isfinite(x) || !isfinite(y) || !isfinite(size) || !isfinite(alpha)) return false;
        if (x < 0 || x > 1 || y < 0 || y > 1) return false;
        if (size < MIN_SIZE || size > MAX_SIZE) return false;
        if (alpha < 0.15f || alpha > 1.0f) return false;
        parsed.slot[control] = (tl_slot_t){x, y, size, alpha};
        seen[control] = true;
        line = strchr(line, '\n');
    }
    for (int control = 0; control < TL_COUNT; ++control)
        if (!seen[control]) return false;
    // Quantise to the printed precision so serialise/parse round trips are
    // byte stable and a saved layout does not drift.
    for (int control = 0; control < TL_COUNT; ++control) {
        tl_slot_t *slot = &parsed.slot[control];
        slot->x = roundf(slot->x * 10000) / 10000;
        slot->y = roundf(slot->y * 10000) / 10000;
        slot->size = roundf(slot->size * 10000) / 10000;
        slot->alpha = roundf(slot->alpha * 100) / 100;
    }
    opacity = roundf(opacity * 100) / 100;
    parsed.opacity = opacity;
    *layout = parsed;
    return true;
}

void tl_stick(float dx, float dy, float deadzone, float expo, float *out_x, float *out_y) {
    float x = 0, y = 0;
    if (isfinite(dx) && isfinite(dy)) {
        float magnitude = sqrtf(dx * dx + dy * dy);
        if (magnitude > deadzone) {
            float scaled = (magnitude - deadzone) / (1 - deadzone);
            if (scaled > 1) scaled = 1;
            if (expo > 0) scaled = scaled * (1 - expo) + scaled * scaled * expo;
            x = dx / magnitude * scaled;
            y = dy / magnitude * scaled;
        }
    }
    if (out_x) *out_x = x;
    if (out_y) *out_y = y;
}
