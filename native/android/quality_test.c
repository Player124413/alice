#include "quality.h"
#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%s failed\n", #expr); return 1; } } while (0)

// Run a steady frame rate and report the tier after the run.
static int settle(alice_governor_t *governor, double frame_ms, int frames) {
    for (int i = 0; i < frames; ++i) AliceGovernorFrame(governor, frame_ms);
    return AliceGovernorTier(governor);
}

int main(void) {
    // The ladder is monotonic: every step costs resolution or detail, never
    // both less. A future edit that inverts a step would let the governor
    // oscillate.
    for (int tier = 1; tier < ALICE_QUALITY_TIERS; ++tier) {
        alice_quality_t a = AliceQualityTier(tier - 1), b = AliceQualityTier(tier);
        CHECK(b.render_scale < a.render_scale);
        CHECK(b.particle_ratio <= a.particle_ratio);
        CHECK(b.lod_bias >= a.lod_bias);
        CHECK(b.subdivisions >= a.subdivisions);
    }
    CHECK(AliceQualityTier(-1).render_scale == AliceQualityTier(0).render_scale);
    CHECK(AliceQualityTier(99).render_scale == AliceQualityTier(ALICE_QUALITY_TIERS - 1).render_scale);
    CHECK(AliceQualityPreset(ALICE_QUALITY_PERFORMANCE).render_scale <
          AliceQualityPreset(ALICE_QUALITY_QUALITY).render_scale);

    // A device that holds the budget keeps full resolution. The launcher's
    // Quality and Performance presets stay where the player put them.
    alice_governor_t g;
    AliceGovernorInit(&g, ALICE_QUALITY_BALANCED, 60);
    CHECK(AliceGovernorTier(&g) == 1);
    // 16.4 ms is inside the budget but not headroom; the governor keeps the
    // tier it started with rather than chasing resolution.
    CHECK(settle(&g, 16.4, 4000) == 1);
    AliceGovernorInit(&g, ALICE_QUALITY_QUALITY, 60);
    CHECK(settle(&g, 33.0, 4000) == 0);
    AliceGovernorInit(&g, ALICE_QUALITY_PERFORMANCE, 60);
    CHECK(settle(&g, 8.0, 4000) == 3);

    // 25 fps for four seconds must walk down the whole ladder but not past it.
    AliceGovernorInit(&g, ALICE_QUALITY_BALANCED, 60);
    CHECK(settle(&g, 40.0, 240) == ALICE_QUALITY_TIERS - 1);
    CHECK(settle(&g, 40.0, 4000) == ALICE_QUALITY_TIERS - 1);

    // Recovery needs sustained headroom: 100 frames are not enough, 400 are.
    AliceGovernorInit(&g, ALICE_QUALITY_BALANCED, 60);
    settle(&g, 40.0, 240);
    int low = AliceGovernorTier(&g);
    CHECK(settle(&g, 8.0, 100) == low);
    CHECK(settle(&g, 8.0, 400) == low - 1);

    // A single stall, or a run of stalls shorter than the hold, changes
    // nothing. Level loads and notifications must not cost resolution.
    AliceGovernorInit(&g, ALICE_QUALITY_BALANCED, 60);
    for (int i = 0; i < 20; ++i) {
        AliceGovernorFrame(&g, 250.0);   // ignored: over four frames long
        CHECK(AliceGovernorTier(&g) == 1);
        AliceGovernorFrame(&g, 16.0);
    }
    for (int i = 0; i < 10; ++i) AliceGovernorFrame(&g, 40.0);
    CHECK(AliceGovernorTier(&g) == 1);

    // Every second frame late averages 28 ms, a real deficit: the governor
    // walks all the way down instead of waiting for continuous misses.
    for (int i = 0; i < 40; ++i) {
        AliceGovernorFrame(&g, 40.0);
        AliceGovernorFrame(&g, 16.0);
    }
    CHECK(AliceGovernorTier(&g) == ALICE_QUALITY_TIERS - 1);

    // A 30 Hz target grants twice the budget.
    AliceGovernorInit(&g, ALICE_QUALITY_BALANCED, 30);
    CHECK(g.budget_ms == 1000.0 / 30);
    CHECK(settle(&g, 30.0, 2000) == 1);

    // Nonsense samples are ignored rather than trusted.
    AliceGovernorInit(&g, ALICE_QUALITY_BALANCED, 60);
    CHECK(AliceGovernorFrame(&g, 0) == -1);
    CHECK(AliceGovernorFrame(&g, -5) == -1);
    CHECK(AliceGovernorTier(&g) == 1);
    return 0;
}
