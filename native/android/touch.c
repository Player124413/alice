#include "q_shared.h"
#include "qcommon.h"
#include "host.h"
#include "gamepad.h"
#include "touch.h"
#include <SDL3/SDL.h>

#define MAX_POINTERS 10
// A look flick shorter than this is full deflection; slower drags scale down.
#define LOOK_FULL_PIXELS 14.0f
// The knob follows the thumb outside the ring but never further than this.
#define STICK_TRAVEL 1.35f

typedef struct {
    int control;
    float x, y;
    float anchor_x, anchor_y;
    bool down;
} pointer_t;

static struct {
    SDL_Joystick *pad;
    SDL_Mutex *lock;
    tl_layout_t layout;
    pointer_t pointers[MAX_POINTERS];
    bool pressed[TL_COUNT];
    float move[2], look[2];
    float pending_look[2];
    int width, height;
    int insets[4];
    bool editing, ready, attached;
    bool applied[TL_COUNT];
    bool flush;
    int queue_save, queue_load;
    int selected;
    int tier;
    float render_scale;
    float frame_ms, average_ms;
} touch;

static cvar_t *enabled, *deadzone, *look_expo, *look_speed, *move_curve;

// The activity can save the layout and the launcher's preset before the
// engine thread has started, so keep them until AliceTouchInit() runs.
static struct {
    char layout[2048];
    int preset;
    float opacity;
    // The view is measured, and reports its size and the system bar insets,
    // before the engine thread has created the model, so keep the last values.
    int width, height;
    int insets[4];
} pending = {.preset = -1, .opacity = 0};

void AliceTouchRegister(void) {
    enabled = Cvar_Get("touch_enabled", "1", CVAR_ARCHIVE);
    deadzone = Cvar_Get("touch_deadzone", "0", CVAR_ARCHIVE);
    look_expo = Cvar_Get("touch_lookExpo", "0.35", CVAR_ARCHIVE);
    look_speed = Cvar_Get("touch_lookSpeed", "1", CVAR_ARCHIVE);
    move_curve = Cvar_Get("touch_moveExpo", "0.2", CVAR_ARCHIVE);
}

static void lock(void) {
    if (touch.lock) SDL_LockMutex(touch.lock);
}

static void unlock(void) {
    if (touch.lock) SDL_UnlockMutex(touch.lock);
}

void AliceTouchInit(void) {
    AliceTouchRegister();
    memset(&touch, 0, sizeof(touch));
    touch.lock = SDL_CreateMutex();
    touch.width = 1280;
    touch.height = 720;
    touch.selected = -1;
    tl_defaults(&touch.layout, TL_PRESET_CLASSIC);
    touch.tier = 0;
    touch.render_scale = 1.0f;
    if (pending.preset >= 0) tl_defaults(&touch.layout, pending.preset);
    if (pending.opacity > 0) tl_set_opacity(&touch.layout, pending.opacity);
    PadInit();
    // The overlay drives the engine through a virtual gamepad, which reuses
    // the port's dead zone, binding, prompt and menu handling unchanged.
    touch.pad = VirtualPadAttach("Alice touch controls", false);
    touch.attached = touch.pad != NULL;
    if (!touch.attached) Com_Printf("Touch controls need a gamepad subsystem\n");
    touch.ready = true;
    if (pending.width > 0) AliceTouchResize(pending.width, pending.height);
    AliceTouchInsets(pending.insets[0], pending.insets[1], pending.insets[2], pending.insets[3]);
    // A layout saved by the editor is replayed now that the model is live;
    // before this point AliceTouchSetLayout() only remembers the text.
    if (pending.layout[0]) AliceTouchSetLayout(pending.layout);
    Com_Printf("Touch controls ready: %d controls, %dx%d\n", TL_COUNT, touch.width, touch.height);
}

void AliceTouchShutdown(void) {
    AliceTouchReleaseAll();
    if (touch.lock) SDL_DestroyMutex(touch.lock);
    touch.lock = NULL;
    memset(&touch, 0, sizeof(touch));
}

void AliceTouchResize(int width, int height) {
    if (width < 1 || height < 1) return;
    if (!touch.ready) {
        pending.width = width;
        pending.height = height;
        return;
    }
    lock();
    touch.width = width;
    touch.height = height;
    unlock();
}

void AliceTouchInsets(int left, int top, int right, int bottom) {
    if (!touch.ready) {
        pending.insets[0] = left;
        pending.insets[1] = top;
        pending.insets[2] = right;
        pending.insets[3] = bottom;
        return;
    }
    lock();
    touch.insets[0] = left;
    touch.insets[1] = top;
    touch.insets[2] = right;
    touch.insets[3] = bottom;
    unlock();
}

static void press(int control, bool down);

// Losing focus, pausing or opening the editor must not leave a virtual button
// (or the camera stick) held down in the engine.
void AliceTouchReleaseAll(void) {
    lock();
    for (int i = 0; i < TL_COUNT; ++i)
        if (touch.pressed[i]) press(i, false);
    for (int i = 0; i < MAX_POINTERS; ++i) touch.pointers[i] = (pointer_t){-1, 0, 0, 0, 0, false};
    touch.move[0] = touch.move[1] = touch.look[0] = touch.look[1] = 0;
    touch.pending_look[0] = touch.pending_look[1] = 0;
    // The next frame pushes zeroed axes and released buttons, wherever this
    // was called from.
    touch.flush = true;
    unlock();
}

static float half_extent(int control) {
    return tl_zone_radius(&touch.layout, control, (float)touch.width, (float)touch.height);
}

static bool is_stick(int control) { return control == TL_MOVE || control == TL_LOOK; }

// Turn a touch position into a stick vector. The ring drawn on screen stays
// where the layout puts it; the anchor is the point where the thumb landed,
// so a touch outside the ring (the zone fallback) starts from rest instead of
// jumping straight to full deflection.
static void stick_vector(const pointer_t *pointer, int control, float *x, float *y) {
    float radius = tl_zone_radius(&touch.layout, control, (float)touch.width, (float)touch.height);
    if (!(radius > 1)) {
        *x = *y = 0;
        return;
    }
    float dx = (pointer->x - pointer->anchor_x) / radius;
    float dy = (pointer->y - pointer->anchor_y) / radius;
    float magnitude = sqrtf(dx * dx + dy * dy);
    if (magnitude > STICK_TRAVEL) {
        dx *= STICK_TRAVEL / magnitude;
        dy *= STICK_TRAVEL / magnitude;
    }
    *x = dx;
    *y = dy;
}

static bool held_elsewhere(int pointer, int control) {
    for (int i = 0; i < MAX_POINTERS; ++i)
        if (i != pointer && touch.pointers[i].down && touch.pointers[i].control == control)
            return true;
    return false;
}

void AliceTouchEvent(int action, int pointer, float x, float y) {
    if (!touch.ready || pointer < 0 || pointer >= MAX_POINTERS) return;
    if (enabled && !enabled->integer) return;
    lock();
    if (action == 3) {
        unlock();
        AliceTouchReleaseAll();
        return;
    }
    pointer_t *entry = &touch.pointers[pointer];
    if (action == 0) {
        if (entry->down) {
            // A duplicate down for the same finger: finish the old gesture
            // first so buttons cannot stick.
            float px = entry->x, py = entry->y;
            unlock();
            AliceTouchEvent(2, pointer, px, py);
            lock();
            entry = &touch.pointers[pointer];
        }
        if (touch.editing) {
            touch.editing = true;
            touch.selected = tl_hit_test(&touch.layout, x, y, (float)touch.width, (float)touch.height);
            *entry = (pointer_t){touch.selected, x, y, x, y, true};
            unlock();
            return;
        }
        int control = tl_hit_test(&touch.layout, x, y, (float)touch.width, (float)touch.height);
        float anchor_x = x, anchor_y = y;
        if (is_stick(control)) {
            // Snap the anchor to the ring when the thumb lands on it, so the
            // knob direction matches where the thumb is relative to the ring
            // the player can see.
            const tl_slot_t *slot = &touch.layout.slot[control];
            float radius = tl_zone_radius(&touch.layout, control, (float)touch.width,
                                          (float)touch.height);
            float cx = slot->x * touch.width, cy = slot->y * touch.height;
            if (hypotf(x - cx, y - cy) <= radius) {
                anchor_x = cx;
                anchor_y = cy;
            }
            touch.pressed[control] = true;
        }
        *entry = (pointer_t){control, x, y, anchor_x, anchor_y, true};
        if (control >= 0 && !is_stick(control)) press(control, true);
        unlock();
        return;
    }
    if (!entry->down) {
        unlock();
        return;
    }
    if (touch.editing) {
        if (action == 2) *entry = (pointer_t){-1, 0, 0, 0, 0, false};
        else {
            entry->x = x;
            entry->y = y;
        }
        unlock();
        return;
    }
    int control = entry->control;
    if (control >= 0 && is_stick(control)) {
        if (control == TL_LOOK) {
            touch.pending_look[0] += (x - entry->x) / LOOK_FULL_PIXELS;
            touch.pending_look[1] += (y - entry->y) / LOOK_FULL_PIXELS;
        }
        entry->x = x;
        entry->y = y;
        if (action == 2) {
            *entry = (pointer_t){-1, 0, 0, 0, 0, false};
            if (!held_elsewhere(pointer, control)) {
                touch.pressed[control] = false;
                if (control == TL_MOVE) touch.move[0] = touch.move[1] = 0;
                if (control == TL_LOOK) touch.look[0] = touch.look[1] = 0;
            }
        }
        unlock();
        return;
    }
    entry->x = x;
    entry->y = y;
    if (action == 2) {
        if (control >= 0 && !held_elsewhere(pointer, control)) press(control, false);
        *entry = (pointer_t){-1, 0, 0, 0, 0, false};
    }
    unlock();
}

// The overlay runs on the UI thread; SDL's virtual joystick and the engine's
// command buffer belong to the engine thread. press() therefore only records
// the new state (and any one-shot command), and AliceTouchFrame() applies it
// once per frame. That keeps the gesture layer free of thread assumptions and
// costs no more than a frame of latency on the buttons.
static void press(int control, bool down) {
    if (control < 0 || control >= TL_COUNT) return;
    if (touch.pressed[control] == down) return;
    touch.pressed[control] = down;
    if (!down) return;
    if (control == TL_QUICKSAVE) ++touch.queue_save;
    else if (control == TL_QUICKLOAD) ++touch.queue_load;
}

static void apply_pad(void) {
    if (!touch.attached || !touch.pad) return;
    bool changed = touch.flush;
    touch.flush = false;
    for (int control = 0; control < TL_COUNT; ++control) {
        if (touch.applied[control] == touch.pressed[control]) continue;
        bool down = touch.pressed[control];
        touch.applied[control] = down;
        changed = true;
        switch (control) {
        case TL_JUMP: SDL_SetJoystickVirtualButton(touch.pad, SDL_GAMEPAD_BUTTON_SOUTH, down); break;
        case TL_USE: SDL_SetJoystickVirtualButton(touch.pad, SDL_GAMEPAD_BUTTON_EAST, down); break;
        case TL_PAUSE: SDL_SetJoystickVirtualButton(touch.pad, SDL_GAMEPAD_BUTTON_START, down); break;
        case TL_CAT: SDL_SetJoystickVirtualButton(touch.pad, SDL_GAMEPAD_BUTTON_BACK, down); break;
        case TL_PREV_ITEM: SDL_SetJoystickVirtualButton(touch.pad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, down); break;
        case TL_NEXT_ITEM: SDL_SetJoystickVirtualButton(touch.pad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, down); break;
        case TL_ATTACK:
            SDL_SetJoystickVirtualAxis(touch.pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, down ? 32767 : 0);
            break;
        case TL_SECONDARY:
            SDL_SetJoystickVirtualAxis(touch.pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, down ? 32767 : 0);
            break;
        default:
            // The sticks are continuous and are written every frame below;
            // quick save and load are console commands, not pad buttons.
            break;
        }
    }
    static Sint16 last[4] = {-32768, -32768, -32768, -32768};
    Sint16 axes[4] = {
        (Sint16)(touch.move[0] * 32767), (Sint16)(-touch.move[1] * 32767),
        (Sint16)(touch.look[0] * 32767), (Sint16)(-touch.look[1] * 32767),
    };
    for (int i = 0; i < 4; ++i) {
        if (axes[i] == last[i]) continue;
        last[i] = axes[i];
        changed = true;
        SDL_SetJoystickVirtualAxis(touch.pad, SDL_GAMEPAD_AXIS_LEFTX + i, axes[i]);
    }
    if (changed) SDL_UpdateJoysticks();
}

void AliceTouchFrame(void) {
    if (!touch.ready) return;
    float move_x = 0, move_y = 0, look_x = 0, look_y = 0;
    lock();
    for (int i = 0; i < MAX_POINTERS; ++i) {
        pointer_t *pointer = &touch.pointers[i];
        if (!pointer->down || pointer->control < 0) continue;
        float x = 0, y = 0;
        stick_vector(pointer, pointer->control, &x, &y);
        if (pointer->control == TL_MOVE) {
            move_x = x;
            move_y = y;
        }
    }
    float dz = deadzone ? SDL_clamp(deadzone->value, 0.0f, 0.5f) : 0.0f;
    float mexpo = move_curve ? SDL_clamp(move_curve->value, 0.0f, 1.0f) : 0.0f;
    tl_stick(move_x, move_y, dz, mexpo, &touch.move[0], &touch.move[1]);
    // Look is a flick: the accumulated drag decays into an axis value, which
    // the port's own right-stick smoothing then follows.
    float speed = look_speed ? SDL_max(look_speed->value, 0.05f) : 1.0f;
    float expo = look_expo ? SDL_clamp(look_expo->value, 0.0f, 1.0f) : 0.0f;
    look_x = SDL_clamp(touch.pending_look[0] * speed, -1.0f, 1.0f);
    look_y = SDL_clamp(touch.pending_look[1] * speed, -1.0f, 1.0f);
    float shaped_x = look_x * (1 - expo) + look_x * fabsf(look_x) * expo;
    float shaped_y = look_y * (1 - expo) + look_y * fabsf(look_y) * expo;
    // Decay: a flick gives about a tenth of a second of motion, and a held
    // drag keeps re-adding to it.
    touch.pending_look[0] *= 0.30f;
    touch.pending_look[1] *= 0.30f;
    if (fabsf(touch.pending_look[0]) < 0.001f) touch.pending_look[0] = 0;
    if (fabsf(touch.pending_look[1]) < 0.001f) touch.pending_look[1] = 0;
    float look_target[2] = {shaped_x, shaped_y};
    // Small blend keeps the axis continuous instead of stepping per frame.
    touch.look[0] += (look_target[0] - touch.look[0]) * 0.7f;
    touch.look[1] += (look_target[1] - touch.look[1]) * 0.7f;
    int saves = touch.queue_save, loads = touch.queue_load;
    touch.queue_save = touch.queue_load = 0;
    unlock();
    // Console commands run on the engine thread, in frame order.
    for (int i = 0; i < saves; ++i) Cbuf_AddText("savegame quicksave\n");
    for (int i = 0; i < loads; ++i) Cbuf_AddText("loadgame quicksave\n");
    apply_pad();
}

int AliceTouchSnapshot(float *out, int capacity) {
    int needed = TOUCH_SNAPSHOT_HEADER + TL_COUNT * TOUCH_SNAPSHOT_STRIDE;
    if (!out || capacity < needed) return needed;
    lock();
    out[0] = (float)TL_COUNT;
    out[1] = (float)touch.width;
    out[2] = (float)touch.height;
    out[3] = touch.editing ? 1.0f : 0.0f;
    out[4] = (float)touch.layout.preset;
    out[5] = touch.layout.opacity;
    out[6] = touch.frame_ms;
    out[7] = touch.average_ms;
    out[8] = (float)touch.tier;
    out[9] = touch.render_scale;
    for (int control = 0; control < TL_COUNT; ++control) {
        float *row = out + TOUCH_SNAPSHOT_HEADER + control * TOUCH_SNAPSHOT_STRIDE;
        const tl_slot_t *slot = &touch.layout.slot[control];
        row[0] = slot->x * touch.width;
        row[1] = slot->y * touch.height;
        row[2] = half_extent(control);
        row[3] = slot->alpha * touch.layout.opacity;
        row[4] = touch.pressed[control] ? 1.0f : 0.0f;
        row[5] = touch.editing && touch.selected == control ? 1.0f : 0.0f;
        // Sticks also report the knob offset so the overlay can draw travel.
        if (control == TL_MOVE) {
            row[6] = touch.move[0];
            row[7] = touch.move[1];
        } else if (control == TL_LOOK) {
            row[6] = touch.look[0];
            row[7] = touch.look[1];
        } else {
            row[6] = 0;
            row[7] = 0;
        }
    }
    unlock();
    return needed;
}

bool AliceTouchGetLayout(char *out, size_t size) {
    lock();
    size_t written = tl_serialize(&touch.layout, out, size);
    unlock();
    return written > 0;
}

bool AliceTouchSetLayout(const char *text) {
    tl_layout_t parsed;
    if (!tl_parse(&parsed, text)) return false;
    if (!touch.ready) {
        SDL_strlcpy(pending.layout, text, sizeof(pending.layout));
        return true;
    }
    lock();
    float safe[4] = {
        (float)touch.insets[0] / SDL_max(touch.width, 1),
        (float)touch.insets[1] / SDL_max(touch.height, 1),
        1.0f - (float)touch.insets[2] / SDL_max(touch.width, 1),
        1.0f - (float)touch.insets[3] / SDL_max(touch.height, 1),
    };
    tl_clamp_all(&parsed, safe, (float)touch.width, (float)touch.height);
    touch.layout = parsed;
    unlock();
    return true;
}

void AliceTouchPreset(int preset) {
    if (!touch.ready) {
        pending.preset = preset;
        return;
    }
    lock();
    tl_defaults(&touch.layout, preset);
    touch.selected = -1;
    unlock();
}

bool AliceTouchEditing(void) { return touch.editing; }

void AliceTouchEditBegin(void) {
    AliceTouchReleaseAll();
    lock();
    touch.editing = true;
    touch.selected = -1;
    unlock();
}
int AliceTouchSelected(void) { return touch.selected; }

void AliceTouchEditEnd(void) {
    lock();
    touch.editing = false;
    touch.selected = -1;
    for (int i = 0; i < MAX_POINTERS; ++i) touch.pointers[i].down = false;
    unlock();
}

bool AliceTouchEditPick(float x, float y) {
    int control = tl_hit_test(&touch.layout, x, y, (float)touch.width, (float)touch.height);
    lock();
    touch.editing = true;
    touch.selected = control;
    unlock();
    return control >= 0;
}

static void safe_area(float *safe) {
    safe[0] = (float)touch.insets[0] / SDL_max(touch.width, 1);
    safe[1] = (float)touch.insets[1] / SDL_max(touch.height, 1);
    safe[2] = 1.0f - (float)touch.insets[2] / SDL_max(touch.width, 1);
    safe[3] = 1.0f - (float)touch.insets[3] / SDL_max(touch.height, 1);
}

bool AliceTouchEditDrag(float dx, float dy) {
    if (!touch.editing || touch.selected < 0) return false;
    lock();
    float safe[4];
    safe_area(safe);
    bool moved = tl_move_by(&touch.layout, touch.selected, dx, dy,
                            (float)touch.width, (float)touch.height, safe);
    unlock();
    return moved;
}

bool AliceTouchEditScale(float factor) {
    if (!touch.editing || touch.selected < 0) return false;
    lock();
    bool scaled = tl_scale_by(&touch.layout, touch.selected, factor,
                              (float)touch.width, (float)touch.height);
    unlock();
    return scaled;
}

bool AliceTouchEditOpacity(float opacity) {
    if (!touch.ready) {
        pending.opacity = opacity;
        return true;
    }
    lock();
    bool changed = tl_set_opacity(&touch.layout, opacity);
    unlock();
    return changed;
}

bool AliceTouchEditReset(void) {
    if (touch.selected < 0) return false;
    lock();
    tl_layout_t defaults;
    tl_defaults(&defaults, touch.layout.preset == TL_PRESET_CUSTOM ? TL_PRESET_CLASSIC
                                                                  : touch.layout.preset);
    touch.layout.slot[touch.selected] = defaults.slot[touch.selected];
    touch.layout.preset = tl_detect_preset(&touch.layout);
    unlock();
    return true;
}

void AliceTouchQualityChanged(int tier, float render_scale) {
    lock();
    touch.tier = tier;
    touch.render_scale = render_scale > 0 ? render_scale : 1.0f;
    unlock();
}

void AliceTouchFrameStats(float frame_ms, float average_ms) {
    lock();
    touch.frame_ms = frame_ms;
    touch.average_ms = average_ms;
    unlock();
}

float AliceTouchRenderScale(void) { return touch.render_scale; }
int AliceTouchQualityTier(void) { return touch.tier; }
float AliceTouchFrameTime(void) { return touch.frame_ms; }
