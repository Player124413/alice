#include "quality.h"

// Each step trades scene resolution for headroom. The resolution steps are
// 10 to 12 percent, below the point where most people notice the change on a
// phone, and geometry knobs follow so weak fill-rate and weak vertex-rate
// devices both get relief.
static const alice_quality_t tiers[ALICE_QUALITY_TIERS] = {
    {1.00f, 100, -2, 1, 2, 60},
    {0.90f, 100, -1, 2, 2, 60},
    {0.80f, 75, 0, 4, 2, 60},
    {0.70f, 50, 1, 8, 2, 60},
    {0.60f, 25, 2, 16, 2, 60},
};

alice_quality_t AliceQualityTier(int tier) {
    if (tier < 0) tier = 0;
    if (tier >= ALICE_QUALITY_TIERS) tier = ALICE_QUALITY_TIERS - 1;
    return tiers[tier];
}

void AliceQualityApplyPreset(alice_quality_t *settings, int target_fps) {
    if (target_fps > 0) settings->max_fps = target_fps;
}

alice_quality_t AliceQualityPreset(int profile) {
    switch (profile) {
    case ALICE_QUALITY_PERFORMANCE: return AliceQualityTier(3);
    case ALICE_QUALITY_QUALITY: return AliceQualityTier(0);
    case ALICE_QUALITY_BALANCED: return AliceQualityTier(1);
    default: return AliceQualityTier(1);
    }
}

int AliceQualityPresetTier(int profile, int target_fps) {
    (void)target_fps;
    switch (profile) {
    case ALICE_QUALITY_PERFORMANCE: return 3;
    case ALICE_QUALITY_QUALITY: return 0;
    default: return 1;
    }
}

void AliceGovernorInit(alice_governor_t *g, int profile, int target_fps) {
    if (target_fps < 0) target_fps = 0;
    g->budget_ms = target_fps > 0 ? 1000.0 / target_fps : 1000.0 / 60.0;
    g->ema_ms = g->budget_ms;
    g->previous_ms = g->budget_ms;
    g->profile = profile;
    // Only the balanced preset follows the measurement. Performance and
    // Quality are promises the player made; Custom means the archived cvars
    // are already what they want.
    g->pinned = profile != ALICE_QUALITY_BALANCED;
    g->tier = AliceQualityPresetTier(profile, target_fps);
    if (g->tier < 0) g->tier = 0;
    if (g->tier >= ALICE_QUALITY_TIERS) g->tier = ALICE_QUALITY_TIERS - 1;
    g->slow_frames = g->fast_frames = g->cooldown = g->spike_frames = 0;
}

void AliceGovernorLock(alice_governor_t *g, int profile, int target_fps) {
    AliceGovernorInit(g, profile, target_fps);
}

int AliceGovernorTier(const alice_governor_t *g) { return g->tier; }
double AliceGovernorAverageMs(const alice_governor_t *g) { return g->ema_ms; }

// A tier drops after a sustained overshoot and comes back only after a long
// stretch of headroom, so the picture cannot oscillate between frames. A
// single stall (level load, texture upload, a notification) never counts:
// frames longer than four budgets are ignored and short bursts need to
// repeat before the governor reacts.
int AliceGovernorFrame(alice_governor_t *g, double frame_ms) {
    if (!(frame_ms > 0)) return -1;
    if (g->pinned) {
        g->ema_ms += (frame_ms - g->ema_ms) * 0.1;
        g->previous_ms = frame_ms;
        return -1;
    }
    if (frame_ms > g->budget_ms * 4) frame_ms = g->previous_ms;
    g->previous_ms = frame_ms;
    g->ema_ms += (frame_ms - g->ema_ms) * 0.1;
    if (g->cooldown > 0) --g->cooldown;

    double budget = g->budget_ms;
    if (g->ema_ms > budget * 1.15) {
        g->fast_frames = 0;
        ++g->slow_frames;
        // Two consecutive late frames at this level are already a real
        // deficit; wait for a few more before giving up resolution.
        if (frame_ms > budget * 1.5) ++g->spike_frames;
        if (g->slow_frames >= 24 && g->cooldown == 0 && g->tier < ALICE_QUALITY_TIERS - 1) {
            ++g->tier;
            g->slow_frames = g->spike_frames = 0;
            g->cooldown = 20;
            return g->tier;
        }
    } else {
        g->slow_frames = 0;
        g->spike_frames = 0;
    }

    if (g->ema_ms < budget * 0.82) {
        ++g->fast_frames;
        // Climbing back is deliberately slow: a level with a light view must
        // not spend the next heavy room's headroom.
        if (g->fast_frames >= 360 && g->cooldown == 0 && g->tier > 0) {
            --g->tier;
            g->fast_frames = 0;
            g->cooldown = 90;
            return g->tier;
        }
    } else {
        g->fast_frames = 0;
    }
    return -1;
}
