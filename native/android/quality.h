#pragma once
// Deterministic frame-budget governor for the Android port.
//
// The recovered engine draws a fixed amount of geometry per view and the
// renderer already batches by shader stage, so the only knobs that matter on
// a phone are how many pixels the scene covers and how much optional detail
// survives culling. Both are cheap to change at runtime and both keep the
// simulation untouched, which is what keeps 60 Hz reachable on 32-bit
// hardware without changing gameplay, timing or saves.
//
// This header is engine free so the table, the hysteresis and the tier
// arithmetic can be tested on the host.

#include <stdint.h>

typedef enum {
    ALICE_QUALITY_PERFORMANCE = 0,
    ALICE_QUALITY_BALANCED = 1,
    ALICE_QUALITY_QUALITY = 2,
    ALICE_QUALITY_CUSTOM = 3
} alice_quality_profile_t;

typedef struct {
    float render_scale;   // drawable pixels per axis, 0.4 to 1.0
    int particle_ratio;   // cg_particledistanceratio
    int lod_bias;         // r_lodbias
    int subdivisions;     // r_subdivisions
    int primitives;       // r_primitives
    int max_fps;          // com_maxfps
} alice_quality_t;

enum { ALICE_QUALITY_TIERS = 5 };

// Pinned tiers for the three presets. Custom leaves the archived cvars alone.
alice_quality_t AliceQualityTier(int tier);
alice_quality_t AliceQualityPreset(int profile);
int AliceQualityPresetTier(int profile, int target_fps);
void AliceQualityApplyPreset(alice_quality_t *settings, int target_fps);

typedef struct {
    double budget_ms;
    double ema_ms;
    double previous_ms;
    int tier;
    int profile;
    int pinned;
    int slow_frames;
    int fast_frames;
    int cooldown;
    int spike_frames;
} alice_governor_t;

void AliceGovernorInit(alice_governor_t *governor, int profile, int target_fps);
// Feed one presented frame and return the new tier, or -1 when nothing moved.
int AliceGovernorFrame(alice_governor_t *governor, double frame_ms);
// Force a tier, e.g. after the player picks a preset in the launcher.
void AliceGovernorLock(alice_governor_t *governor, int profile, int target_fps);
int AliceGovernorTier(const alice_governor_t *governor);
double AliceGovernorAverageMs(const alice_governor_t *governor);

// Engine side. AliceQualityInit() runs after the cvars exist; the renderer
// calls AliceQualityFrame() with the timestamp of every presented frame.
void AliceQualityInit(void);
void AliceQualityFrame(uint64_t now_ns);
