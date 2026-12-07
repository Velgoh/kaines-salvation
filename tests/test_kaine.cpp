#ifndef KAINE_UNIT_TEST
#define KAINE_UNIT_TEST
#endif
#include "../KaineFullGame.cpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

static bool EqStr(const char* a, const char* b) {
    return a && b && std::strcmp(a, b) == 0;
}

static bool ApproxEq(float a, float b) {
    return std::fabs(a - b) < 0.001f;
}

static void TestAnimationFallbacks() {
    // Calm NPC/dialogue turns vs sprint dash turns
    assert(EqStr(PickGenericFallback("_turn90r"), "_wait_st"));
    assert(EqStr(PickGenericFallback("_turn90l"), "_wait_st"));
    assert(EqStr(PickGenericFallback("_turn180r"), "_wait_st"));
    assert(EqStr(PickGenericFallback("_dashturn"), "_dashTurn"));

    // Scripted stairs/walks & indoor/2D jog & jumps
    assert(EqStr(PickExplicitFallback("_01_walk^lo_01"), "_walk_lp"));
    assert(EqStr(PickExplicitFallback("_jog_lp"), "_run_lp"));
    assert(EqStr(PickExplicitFallback("_roomjump"), "_runJump"));

    // Event crouch/kneel (_eid_all_syagami_s / _lo / _e)
    assert(EqStr(PickExplicitFallback("_eid_all_syagami_s"), "_wait_st"));
    assert(EqStr(PickExplicitFallback("_eid_all_syagami_lo"), "_wait_lp"));
    assert(EqStr(PickExplicitFallback("_eid_all_syagami_e"), "_wait_ed"));

    // Gather / item / meat / talk
    assert(EqStr(PickExplicitFallback("_all_item"), "_wait_st"));
    assert(EqStr(PickExplicitFallback("_meat"), "_wait_st"));
    assert(EqStr(PickExplicitFallback("_eid_all_talk_r"), "_talk_f"));
    assert(EqStr(PickExplicitFallback("_talk_idle_lp"), "_talk_idle_lp"));

    // Boar riding: all 7 must be non-null and pairwise distinct
    const char* boarClips[] = {
        PickExplicitFallback("_boarride_l"),
        PickExplicitFallback("_boarride_r"),
        PickExplicitFallback("_boaridle"),
        PickExplicitFallback("_boarwalk"),
        PickExplicitFallback("_boardash"),
        PickExplicitFallback("_boarout_l"),
        PickExplicitFallback("_boarout_r"),
    };
    std::set<std::string> uniqueBoar;
    for (const char* c : boarClips) {
        assert(c != nullptr);
        assert(uniqueBoar.insert(c).second);
    }

    // Box push/pull resolve to finite one-shots (never hang waiting for a loop to end)
    assert(EqStr(PickExplicitFallback("_box_push"), "_sws_walk_st"));
    assert(EqStr(PickExplicitFallback("_box_pull"), "_sws_walk_ed"));
    assert(EqStr(PickGenericFallback("_boxpull_lp"), "_sws_walk_ed"));
    assert(EqStr(PickGenericFallback("_boxpush_st"), "_sws_walk_st"));

    // Generic _lo / _lp loop vs one-shot classification
    assert(EqStr(PickGenericFallback("_custom_lo"), "_idle_lp"));
    assert(EqStr(PickGenericFallback("_custom_walk_lp"), "_walk_lp"));
    assert(EqStr(PickGenericFallback("_custom_oneshot"), "_walk_ed"));
}

static void TestEnemyAndBombScaling() {
    g_cfg = Config{};

    // Act I (Easy / Normal / Hard) -> 3.5x
    assert(ApproxEq(ComputeEnemyHpMultiplier(0, false, 0, "A_NORTH_FIELD_01"), 3.5f));
    assert(ApproxEq(ComputeEnemyHpMultiplier(0, false, 1, "A_NORTH_FIELD_01"), 3.5f));
    assert(ApproxEq(ComputeEnemyHpMultiplier(0, false, 2, "A_NORTH_FIELD_01"), 3.5f));

    // Act II -> Easy/Normal 3.5x, Hard 1.0x
    assert(ApproxEq(ComputeEnemyHpMultiplier(2, true, 0, "B_NORTH_FIELD_01"), 3.5f));
    assert(ApproxEq(ComputeEnemyHpMultiplier(2, true, 1, "B_NORTH_FIELD_01"), 3.5f));
    assert(ApproxEq(ComputeEnemyHpMultiplier(2, true, 2, "B_NORTH_FIELD_01"), 1.0f));

    // Genuine Route E (phase=4 or E_* stage) -> 1.0x across all difficulties
    assert(ApproxEq(ComputeEnemyHpMultiplier(4, true, 0, "E_FOREST_FIELD_04"), 1.0f));
    assert(ApproxEq(ComputeEnemyHpMultiplier(4, true, 2, "E_FOREST_FIELD_04"), 1.0f));
    assert(ApproxEq(ComputeEnemyHpMultiplier(0, false, 2, "E_CLIFF_VILLAGE_01"), 1.0f));

    // FlatHpMultiplier override
    g_cfg.flatHpMult = 2.0f;
    assert(ApproxEq(ComputeEnemyHpMultiplier(0, false, 1, "A_NORTH_FIELD_01"), 2.0f));
    assert(ApproxEq(ComputeEnemyHpMultiplier(4, true, 2, "E_FOREST_FIELD_04"), 2.0f));
    g_cfg.flatHpMult = 0.0f;

    // Bomb explosion scaling & clamp bounds
    assert(ComputeScaledBombDamage(1.0f) == 500);
    assert(ComputeScaledBombDamage(3.5f) == 1750);
    assert(ComputeScaledBombDamage(0.0f) == 100);
    assert(ComputeScaledBombDamage(200.0f) == 50000);
}

static void TestConfigParsing() {
    assert(ApproxEq(ParseClampedFloat("2.5", 1.0f, 0.5f, 5.0f), 2.5f));
    assert(ApproxEq(ParseClampedFloat("-3.0", 1.0f, 0.5f, 5.0f), 0.5f));
    assert(ApproxEq(ParseClampedFloat("999.0", 1.0f, 0.5f, 5.0f), 5.0f));
    assert(ApproxEq(ParseClampedFloat("NaN", 1.8f, 0.5f, 10.0f), 1.8f));
    assert(ApproxEq(ParseClampedFloat("abc", 3.5f, 0.0f, 100.0f), 3.5f));
    assert(ApproxEq(ParseClampedFloat("", 0.45f, 0.05f, 5.0f), 0.45f));
}

int main() {
    TestAnimationFallbacks();
    TestEnemyAndBombScaling();
    TestConfigParsing();
    std::printf("All tests passed!\n");
    return 0;
}
