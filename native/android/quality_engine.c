// Engine side of the frame-budget governor: read the launcher's choice from
// cvars, measure presented frames and move the quality ladder while the
// player is in the game.
#include "q_shared.h"
#include "qcommon.h"
#include "host.h"
#include "quality.h"
#include "touch.h"

static struct {
    alice_governor_t governor;
    cvar_t *profile, *scale, *stats;
    int applied;
} q;

static void apply_tier(int tier) {
    alice_quality_t settings = AliceQualityTier(tier);
    if (q.scale) Cvar_SetValue("r_renderScale", settings.render_scale);
    // Indexed triangles are the only batch path the ES shim draws from, and
    // the recovered renderer picks it with r_primitives 2.
    Cvar_SetValue("r_primitives", settings.primitives);
    // Geometry and particle knobs only move once resolution alone has not
    // been enough, so the common case keeps the original look.
    if (tier >= 2) {
        Cvar_SetValue("cg_particledistanceratio", settings.particle_ratio);
        Cvar_SetValue("r_lodbias", settings.lod_bias);
        Cvar_SetValue("r_subdivisions", settings.subdivisions);
    }
    q.applied = tier;
    AliceTouchQualityChanged(tier, settings.render_scale);
    Com_Printf("Quality tier %d: scale %.2f, particles %d, lod %d\n", tier,
               settings.render_scale, settings.particle_ratio, settings.lod_bias);
}

void AliceQualityInit(void) {
    q.profile = Cvar_Get("r_mobileQuality", "1", CVAR_ARCHIVE);
    q.scale = Cvar_Get("r_renderScale", "1", CVAR_ARCHIVE);
    q.stats = Cvar_Get("r_mobileStats", "0", CVAR_ARCHIVE);
    int fps = Cvar_VariableIntegerValue("com_maxfps");
    if (fps < 1 || fps > 1000) fps = 60;
    AliceGovernorInit(&q.governor, q.profile->integer, fps);
    if (q.profile->integer == ALICE_QUALITY_CUSTOM) {
        // Keep the player's values and report them to the overlay.
        q.applied = -1;
        AliceTouchQualityChanged(-1, q.scale ? q.scale->value : 1.0f);
        return;
    }
    apply_tier(AliceGovernorTier(&q.governor));
}

void AliceQualityFrame(uint64_t now_ns) {
    static uint64_t previous;
    if (!previous) {
        previous = now_ns;
        return;
    }
    if (now_ns <= previous) return;
    double ms = (double)(now_ns - previous) / 1e6;
    previous = now_ns;
    if (!q.governor.budget_ms) return;
    int tier = AliceGovernorFrame(&q.governor, ms);
    if (tier >= 0) apply_tier(tier);
    if (q.stats && q.stats->integer)
        AliceTouchFrameStats((float)ms, (float)AliceGovernorAverageMs(&q.governor));
}
