#include "touch_layout.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%s failed (line %d)\n", #expr, __LINE__); return 1; } } while (0)

static bool same_layout(const tl_layout_t *a, const tl_layout_t *b) {
    if (a->version != b->version || a->preset != b->preset) return false;
    if (fabsf(a->opacity - b->opacity) > 0.005f) return false;
    for (int i = 0; i < TL_COUNT; ++i) {
        if (fabsf(a->slot[i].x - b->slot[i].x) > 0.0002f) return false;
        if (fabsf(a->slot[i].y - b->slot[i].y) > 0.0002f) return false;
        if (fabsf(a->slot[i].size - b->slot[i].size) > 0.0002f) return false;
        if (fabsf(a->slot[i].alpha - b->slot[i].alpha) > 0.005f) return false;
    }
    return true;
}

int main(void) {
    // Every preset is usable as shipped: inside the drawable, sensible size,
    // no full transparency, and it recognises itself.
    for (int preset = 0; preset < TL_PRESETS; ++preset) {
        tl_layout_t layout;
        tl_defaults(&layout, preset);
        CHECK(layout.version == 1);
        CHECK(layout.preset == preset);
        CHECK(layout.opacity == 1.0f);
        CHECK(tl_detect_preset(&layout) == preset);
        for (int control = 0; control < TL_COUNT; ++control) {
            const tl_slot_t *slot = &layout.slot[control];
            CHECK(slot->size >= 0.03f && slot->size <= 0.3f);
            CHECK(slot->alpha >= 0.5f);
            // Sizes are a fraction of the short edge, so the per-axis radius
            // depends on the aspect the port actually runs at: landscape.
            for (int a = 0; a < 2; ++a) {
                float w = a ? 1920.0f : 2400.0f, h = a ? 1080.0f : 1080.0f;
                float short_edge = fminf(w, h);
                float rx = slot->size * short_edge / w, ry = slot->size * short_edge / h;
                CHECK(slot->x - rx >= -0.001f && slot->x + rx <= 1.001f);
                CHECK(slot->y - ry >= -0.001f && slot->y + ry <= 1.001f);
            }
        }
        // Clamping a shipped preset must be a no-op, so the first edit in the
        // editor never jumps a control.
        tl_layout_t clamped = layout;
        float safe_area[4] = {0, 0, 1, 1};
        tl_clamp_all(&clamped, safe_area, 2400, 1080);
        CHECK(same_layout(&layout, &clamped));
        // The two rings never sit on top of each other.
        CHECK(fabsf(layout.slot[TL_MOVE].x - layout.slot[TL_LOOK].x) > 0.4f);
        // Attack sits above the look ring, where a right thumb curls.
        CHECK(layout.slot[TL_ATTACK].y < layout.slot[TL_LOOK].y);
    }
    tl_layout_t fallback;
    tl_defaults(&fallback, 99);
    CHECK(fallback.preset == TL_PRESET_CLASSIC);
    tl_defaults(&fallback, TL_PRESET_CUSTOM);
    CHECK(fallback.preset == TL_PRESET_CLASSIC);
    CHECK(!tl_valid_preset(99));

    // Hit testing at 2400x1080: every button centre resolves to itself, and
    // an empty stretch of sky resolves to nothing.
    tl_layout_t layout;
    tl_defaults(&layout, TL_PRESET_CLASSIC);
    const float width = 2400, height = 1080;
    for (int control = 0; control < TL_COUNT; ++control) {
        if (control == TL_MOVE || control == TL_LOOK) continue;
        float x = layout.slot[control].x * width;
        float y = layout.slot[control].y * height;
        CHECK(tl_hit_test(&layout, x, y, width, height) == control);
    }
    CHECK(tl_hit_test(&layout, layout.slot[TL_MOVE].x * width,
                      layout.slot[TL_MOVE].y * height, width, height) == TL_MOVE);
    CHECK(tl_hit_test(&layout, 1200, 100, width, height) == -1);
    // Zones: a thumb that lands well below the rings still drives them.
    CHECK(tl_hit_test(&layout, 60, 1040, width, height) == TL_MOVE);
    CHECK(tl_hit_test(&layout, 2340, 1040, width, height) == TL_LOOK);

    // A button dragged over a ring wins: the topmost control takes the touch.
    tl_layout_t overlap;
    tl_defaults(&overlap, TL_PRESET_CLASSIC);
    overlap.slot[TL_JUMP].x = overlap.slot[TL_LOOK].x;
    overlap.slot[TL_JUMP].y = overlap.slot[TL_LOOK].y;
    CHECK(tl_hit_test(&overlap, overlap.slot[TL_LOOK].x * width,
                      overlap.slot[TL_LOOK].y * height, width, height) == TL_JUMP);

    // Editing keeps controls on screen and remembers that the layout is now
    // custom. Safe area (a notch on the left, a gesture bar at the bottom).
    float safe[4] = {0.04f, 0.03f, 0.97f, 0.94f};
    tl_layout_t edited;
    tl_defaults(&edited, TL_PRESET_CLASSIC);
    CHECK(tl_move_by(&edited, TL_ATTACK, -5000, -5000, width, height, safe));
    {
        float short_edge = fminf(width, height);
        float rx = edited.slot[TL_ATTACK].size * short_edge / width;
        float ry = edited.slot[TL_ATTACK].size * short_edge / height;
        CHECK(edited.slot[TL_ATTACK].x >= safe[0] + rx - 0.001f);
        CHECK(edited.slot[TL_ATTACK].y >= safe[1] + ry - 0.001f);
        CHECK(edited.slot[TL_ATTACK].x <= safe[2] - rx + 0.001f);
        CHECK(edited.slot[TL_ATTACK].y <= safe[3] - ry + 0.001f);
    }
    CHECK(edited.preset == TL_PRESET_CUSTOM);
    CHECK(tl_move_by(&edited, TL_ATTACK, 0, 0, width, height, safe) == false);
    CHECK(tl_scale_by(&edited, TL_JUMP, 10, width, height));
    CHECK(edited.slot[TL_JUMP].size <= 0.3f + 1e-6f);
    CHECK(tl_scale_by(&edited, TL_JUMP, 0.0001f, width, height));
    CHECK(edited.slot[TL_JUMP].size >= 0.035f - 1e-6f);
    CHECK(!tl_scale_by(&edited, TL_JUMP, 0, width, height));
    CHECK(!tl_scale_by(&edited, TL_COUNT, 1.0f, width, height));
    CHECK(tl_set_opacity(&edited, 0.02f));
    CHECK(edited.opacity == 0.2f);
    CHECK(tl_set_opacity(&edited, 5.0f));
    CHECK(edited.opacity == 1.0f);
    CHECK(!tl_set_opacity(&edited, NAN));

    // Nonsense values in a layout file are repaired, not trusted.
    tl_layout_t broken;
    tl_defaults(&broken, TL_PRESET_CLASSIC);
    broken.slot[TL_LOOK].x = NAN;
    broken.slot[TL_JUMP].size = 99;
    broken.opacity = INFINITY;
    tl_clamp_all(&broken, safe, width, height);
    CHECK(isfinite(broken.slot[TL_LOOK].x) && isfinite(broken.opacity));
    CHECK(broken.slot[TL_JUMP].size <= 0.3f);

    // Serialise and parse round trip, including an edited layout.
    char text[2048];
    tl_layout_t restored;
    size_t size = tl_serialize(&edited, text, sizeof(text));
    CHECK(size > 0);
    CHECK(strstr(text, "preset=4") != NULL);  // edited layouts report custom
    CHECK(strstr(text, "move ") != NULL);
    CHECK(tl_parse(&restored, text));
    CHECK(same_layout(&edited, &restored));
    char second[2048];
    CHECK(tl_serialize(&restored, second, sizeof(second)) == size);
    CHECK(memcmp(text, second, size) == 0);
    // A short buffer must not produce half a layout.
    char tiny[32];
    CHECK(tl_serialize(&edited, tiny, sizeof(tiny)) == 0);
    CHECK(tiny[0] == 0);
    // Rejections.
    CHECK(!tl_parse(&restored, "v2 preset=1 opacity=1.00\n"));
    CHECK(!tl_parse(&restored, "v1 preset=1 opacity=1.00\n"));
    CHECK(!tl_parse(&restored, "v1 preset=1 opacity=1.00\nmove 0.1 0.1 0.1 1.0\n"));
    CHECK(!tl_parse(&restored, NULL));
    char corrupt[2176];
    snprintf(corrupt, sizeof(corrupt), "%s", text);
    char *jump = strstr(corrupt, "jump ");
    CHECK(jump != NULL);
    jump[5] = '2';  // x out of range
    CHECK(!tl_parse(&restored, corrupt));
    // Unknown trailing text is ignored; a duplicated key is not.
    snprintf(corrupt, sizeof(corrupt), "%snote hello\n", text);
    CHECK(tl_parse(&restored, corrupt));
    snprintf(corrupt, sizeof(corrupt), "%smove 0.2 0.2 0.1 1.0\n", text);
    CHECK(!tl_parse(&restored, corrupt));

    // Stick shaping: dead zone, magnitude restoration, expo and junk input.
    float x = 9, y = 9;
    tl_stick(0, 0, 0.2f, 0.3f, &x, &y);
    CHECK(x == 0 && y == 0);
    tl_stick(0.1f, 0, 0.2f, 0.3f, &x, &y);
    CHECK(x == 0 && y == 0);
    tl_stick(1, 0, 0.2f, 0, &x, &y);
    CHECK(fabsf(x - 1) < 1e-6f && fabsf(y) < 1e-6f);
    tl_stick(0, -1, 0.2f, 0, &x, &y);
    CHECK(fabsf(y + 1) < 1e-6f);
    tl_stick(2, 0, 0.2f, 0, &x, &y);
    CHECK(fabsf(x - 1) < 1e-6f);
    tl_stick(0.5f, 0, 0.2f, 0, &x, &y);
    CHECK(x > 0.3f && x < 0.5f);
    tl_stick(0.5f, 0, 0.2f, 0.5f, &x, &y);
    float expo_x = x;
    tl_stick(0.5f, 0, 0.2f, 0, &x, &y);
    CHECK(expo_x < x);
    // Diagonals keep their direction.
    tl_stick(0.7f, -0.7f, 0.2f, 0, &x, &y);
    CHECK(x > 0 && y < 0 && fabsf(x + y) < 1e-6f);
    tl_stick(NAN, INFINITY, 0.2f, 0, &x, &y);
    CHECK(x == 0 && y == 0);
    tl_stick(0.5f, 0, -2, 0, &x, &y);
    CHECK(x > 0);
    CHECK(strcmp(tl_control_key(TL_LOOK), "look") == 0);
    CHECK(strcmp(tl_control_label(TL_QUICKSAVE), "Save") == 0);
    CHECK(tl_control_key(-1)[0] == 0);
    return 0;
}
