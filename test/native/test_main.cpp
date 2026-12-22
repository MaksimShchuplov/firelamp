// Firmware identity must be defined before any include: config.h and ota_utils.h
// guard their defaults with #ifndef, so these values win throughout the tests.
#define FIRMWARE_VERSION "testver"
#define BUILD_N 42

#include <unity.h>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <string>

#include "arduino_stub.h"

#include "../../src/text_utils.h"
#include "../../src/config.h"
#include "../../src/mqtt_state.h"
#include "../../src/json_number.h"
#include "../../src/frame_stats.h"
#include "../../src/fire_math.h"
#include "../../src/effect_math.h"
#include "../../src/lava_math.h"
#include "../../src/aurora_math.h"
#include "../../src/firefly_math.h"

#include "../../src/ota_utils.h"

#include "fire_model.h"
#include "tongue_fire_frozen.h"

void setUp()    {}
void tearDown() {}

// =============================================================================
//  jsonEscape
// =============================================================================

void test_json_escape_empty() {
    TEST_ASSERT_EQUAL_STRING("", jsonEscape(String("")).c_str());
}

void test_json_escape_plain_ascii() {
    TEST_ASSERT_EQUAL_STRING("hello world", jsonEscape(String("hello world")).c_str());
}

void test_json_escape_double_quote() {
    TEST_ASSERT_EQUAL_STRING("\\\"", jsonEscape(String("\"")).c_str());
}

void test_json_escape_backslash() {
    TEST_ASSERT_EQUAL_STRING("\\\\", jsonEscape(String("\\")).c_str());
}

void test_json_escape_newline() {
    TEST_ASSERT_EQUAL_STRING("\\n", jsonEscape(String("\n")).c_str());
}

void test_json_escape_carriage_return() {
    TEST_ASSERT_EQUAL_STRING("\\r", jsonEscape(String("\r")).c_str());
}

void test_json_escape_tab() {
    TEST_ASSERT_EQUAL_STRING("\\t", jsonEscape(String("\t")).c_str());
}

void test_json_escape_control_chars_stripped() {
    // 0x01 and 0x1F are below 0x20 and not \n/\r/\t — must be removed
    String s; s += (char)0x01; s += (char)0x1F;
    TEST_ASSERT_EQUAL_STRING("", jsonEscape(s).c_str());
}

void test_json_escape_mixed() {
    TEST_ASSERT_EQUAL_STRING("\\\"hi\\nworld\\\\",
        jsonEscape(String("\"hi\nworld\\")).c_str());
}

void test_json_escape_utf8_passthrough() {
    // High bytes (>= 0x80) are not control chars — they pass through unchanged.
    // 0xD0 0xBF is the UTF-8 encoding of U+043F ('п').
    String s; s += (char)0xD0; s += (char)0xBF;
    TEST_ASSERT_EQUAL_STRING("\xD0\xBF", jsonEscape(s).c_str());
}

// =============================================================================
//  truncateUtf8
// =============================================================================

void test_truncate_empty_string() {
    String s("");
    truncateUtf8(s, 5);
    TEST_ASSERT_EQUAL_STRING("", s.c_str());
}

void test_truncate_ascii_under_limit() {
    String s("hello");
    truncateUtf8(s, 10);
    TEST_ASSERT_EQUAL_STRING("hello", s.c_str());
}

void test_truncate_ascii_at_limit() {
    String s("hello");
    truncateUtf8(s, 5);
    TEST_ASSERT_EQUAL_STRING("hello", s.c_str());
}

void test_truncate_ascii_over_limit() {
    String s("hello world");
    truncateUtf8(s, 5);
    TEST_ASSERT_EQUAL_STRING("hello", s.c_str());
}

void test_truncate_limit_zero() {
    String s("hello");
    truncateUtf8(s, 0);
    TEST_ASSERT_EQUAL_STRING("", s.c_str());
}

void test_truncate_cyrillic_no_split() {
    // "Привет" — 6 chars, 12 bytes in UTF-8.
    // Truncate to 3 chars → "При" (6 bytes). Must not split a 2-byte sequence.
    String s("\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82");
    truncateUtf8(s, 3);
    TEST_ASSERT_EQUAL_STRING("\xD0\x9F\xD1\x80\xD0\xB8", s.c_str());  // "При"
    TEST_ASSERT_EQUAL_INT(6, (int)s.length());
}

void test_truncate_mixed_ascii_cyrillic() {
    // "AB" + "Я" (U+042F, 2 bytes) = 3 chars, 4 bytes.
    // Truncate to 2 chars → "AB".
    String s("AB\xD0\xAF");
    truncateUtf8(s, 2);
    TEST_ASSERT_EQUAL_STRING("AB", s.c_str());
}

void test_truncate_three_byte_sequence_no_split() {
    // U+4E16 "世" in UTF-8 is 0xE4 0xB8 0x96 (3 bytes).
    // Two copies = 2 chars, 6 bytes. Truncate to 1 → first char only (3 bytes).
    String s("\xE4\xB8\x96\xE4\xB8\x96");
    truncateUtf8(s, 1);
    TEST_ASSERT_EQUAL_STRING("\xE4\xB8\x96", s.c_str());
    TEST_ASSERT_EQUAL_INT(3, (int)s.length());
}

// =============================================================================
//  isValidMd5
// =============================================================================

void test_md5_valid_lowercase() {
    TEST_ASSERT_TRUE(isValidMd5(String("d41d8cd98f00b204e9800998ecf8427e")));
}

void test_md5_valid_uppercase() {
    TEST_ASSERT_TRUE(isValidMd5(String("D41D8CD98F00B204E9800998ECF8427E")));
}

void test_md5_too_short() {
    TEST_ASSERT_FALSE(isValidMd5(String("d41d8cd98f00b204e9800998ecf8427")));  // 31 chars
}

void test_md5_too_long() {
    TEST_ASSERT_FALSE(isValidMd5(String("d41d8cd98f00b204e9800998ecf8427e0")));  // 33 chars
}

void test_md5_invalid_char() {
    // 'g' is not a valid hex digit
    TEST_ASSERT_FALSE(isValidMd5(String("g41d8cd98f00b204e9800998ecf8427e")));
}

void test_md5_empty() {
    TEST_ASSERT_FALSE(isValidMd5(String("")));
}

// =============================================================================
//  isNewerBuild  (compiled with FIRMWARE_VERSION="testver", BUILD_N=42)
// =============================================================================

void test_newer_build_both_ci_remote_ahead() {
    // Both sides have build numbers → numeric comparison: 43 > 42 → newer
    TEST_ASSERT_TRUE(isNewerBuild(43, String("any")));
}

void test_newer_build_both_ci_same() {
    TEST_ASSERT_FALSE(isNewerBuild(42, String("any")));
}

void test_newer_build_both_ci_remote_behind() {
    TEST_ASSERT_FALSE(isNewerBuild(41, String("any")));
}

void test_newer_build_remote_dev_sha_differs() {
    // remoteBuildN == 0 → SHA fallback; "other123" != "testver" → newer
    TEST_ASSERT_TRUE(isNewerBuild(0, String("other123")));
}

void test_newer_build_remote_dev_sha_same() {
    // remoteBuildN == 0 → SHA fallback; "testver" == "testver" → not newer
    TEST_ASSERT_FALSE(isNewerBuild(0, String("testver")));
}

// ---- isOfferedBuild: the build a crash loop rolled back from ----------------

void test_offered_build_without_a_record_is_just_a_newer_build() {
    TEST_ASSERT_TRUE(isOfferedBuild(43, String("any"), 0));
    TEST_ASSERT_FALSE(isOfferedBuild(42, String("any"), 0));
    TEST_ASSERT_TRUE(isOfferedBuild(0, String("other123"), 0));
}

void test_offered_build_skips_the_rolled_back_one_and_older() {
    TEST_ASSERT_FALSE(isOfferedBuild(50, String("any"), 50));
    TEST_ASSERT_FALSE(isOfferedBuild(49, String("any"), 50));
    TEST_ASSERT_TRUE(isOfferedBuild(51, String("any"), 50));
}

void test_offered_build_record_is_moot_once_a_newer_build_runs() {
    TEST_ASSERT_TRUE(isOfferedBuild(43, String("any"), 41));   // BUILD_N is 42
    TEST_ASSERT_TRUE(isOfferedBuild(43, String("any"), 42));   // the same build put back by hand through /flash
    TEST_ASSERT_FALSE(isOfferedBuild(42, String("any"), 41));
}

void test_offered_build_remote_without_a_number_is_not_suppressed() {
    TEST_ASSERT_TRUE(isOfferedBuild(0, String("other123"), 50));
    TEST_ASSERT_FALSE(isOfferedBuild(0, String("testver"), 50));
}

// ---- rollbackBoot ------------------------------------------------------------

void test_rollback_boot_reports_once_and_stays_restored() {
    RollbackBoot rb = rollbackBoot(0xA1, RB_PENDING, 0xA1);
    TEST_ASSERT_TRUE(rb.restored);
    TEST_ASSERT_TRUE(rb.report);
    TEST_ASSERT_FALSE(rb.skipDump);
    TEST_ASSERT_FALSE(rb.forget);
    rb = rollbackBoot(0xA1, RB_DONE, 0xA1);
    TEST_ASSERT_TRUE(rb.restored);
    TEST_ASSERT_FALSE(rb.report);
    TEST_ASSERT_FALSE(rb.skipDump);
    TEST_ASSERT_FALSE(rb.forget);
}

void test_rollback_boot_never_reads_a_dump_twice_that_took_the_boot_down() {
    const RollbackBoot rb = rollbackBoot(0xA1, RB_REPORTING, 0xA1);
    TEST_ASSERT_TRUE(rb.restored);
    TEST_ASSERT_FALSE(rb.report);
    TEST_ASSERT_TRUE(rb.skipDump);
}

void test_rollback_boot_another_image_drops_the_record() {
    for (uint8_t state : {RB_DONE, RB_PENDING, RB_REPORTING}) {
        const RollbackBoot rb = rollbackBoot(0xA1, state, 0xB2);
        TEST_ASSERT_FALSE(rb.restored);
        TEST_ASSERT_FALSE(rb.report);
        TEST_ASSERT_FALSE(rb.skipDump);
        TEST_ASSERT_TRUE(rb.forget);
    }
}

void test_rollback_boot_without_a_record_does_nothing() {
    for (uint32_t running : {0u, 0xB2u}) {
        const RollbackBoot rb = rollbackBoot(0, RB_PENDING, running);
        TEST_ASSERT_FALSE(rb.restored || rb.report || rb.skipDump || rb.forget);
    }
}

// ---- StallWatch --------------------------------------------------------------

void test_stall_watch_fires_once_at_the_limit() {
    StallWatch w;
    TEST_ASSERT_EQUAL(-1, w.takeStalled(100000, 30000));
    w.arm(5, 1000);
    TEST_ASSERT_EQUAL(-1, w.takeStalled(30999, 30000));
    TEST_ASSERT_EQUAL(5, w.takeStalled(31000, 30000));
    TEST_ASSERT_EQUAL(-1, w.takeStalled(99000, 30000));
}

void test_stall_watch_progress_restarts_the_clock_and_disarm_stops_it() {
    StallWatch w;
    w.arm(0, 1000);                                  // 0 is a valid descriptor
    w.disarm();                                      // a long flash erase ...
    TEST_ASSERT_EQUAL(-1, w.takeStalled(90000, 30000));
    w.arm(0, 90000);                                 // ... is not counted
    TEST_ASSERT_EQUAL(-1, w.takeStalled(119999, 30000));
    TEST_ASSERT_EQUAL(0, w.takeStalled(120000, 30000));
}

void test_stall_watch_survives_the_millis_wrap() {
    StallWatch w;
    w.arm(5, 0xFFFFFF00u);
    TEST_ASSERT_EQUAL(-1, w.takeStalled(0x00000010u, 30000));
    TEST_ASSERT_EQUAL(5, w.takeStalled(30000u - 0x100u, 30000));
}

// =============================================================================
//  Palette regression: contrast == 0 must keep i==0 black (power == 0 edge case)
// =============================================================================

// These call the shipped expressions from fire_math.h. The previous versions
// re-implemented the formulas locally, so reverting fire.cpp left them green.

void test_palette_contrast_zero_i0_stays_black() {
    // At contrast=0 power is 0, and IEEE powf(0,0)==1.0 would map "no heat"
    // (i==0) to max brightness. paletteNorm clamps i==0 unconditionally.
    const float power = palettePower(0);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, power);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, paletteNorm(power, 0));
}

void test_palette_contrast_zero_nonzero_i_full_bright() {
    // With power==0, any i>0 gives powf(x,0)==1.0 — intentional: the palette
    // collapses to maximum brightness, creating a white-hot solid effect.
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 1.0f, paletteNorm(palettePower(0), 128));
}

void test_palette_normal_contrast_midpoint() {
    const float power = palettePower(50);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 1.0f, power);          // linear at 50
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.502f, paletteNorm(power, 128));
}

// --- heatRamp seam behaviour (TUNED, not a defect) ---------------------------
// ramp = (t192 & 0x3F) << 2 wraps to 0 at every multiple of 0x40, so the `>`
// comparisons drop t192==0x40 and t192==0x80 one branch low with ramp==0. The
// resulting zero-intensity entries (palette 86 and 171-172 at contrast 50) are
// the lamp's tuned look: they track an iso-thermal contour through the heat
// field, so they render as thin dark filaments drifting with the flame rather
// than as noise. Smoothing either seam to a bit test flattens the fire; it has
// been tried and reverted. These tests pin both seams.

void test_heat_ramp_lower_seam_stays_dark_on_purpose() {
    for (uint8_t th = 0; th < THEME_COUNT; th++) {
        Rgb8 c = heatRamp(th, 0x40);
        TEST_ASSERT_EQUAL_UINT8(0, c.r);
        TEST_ASSERT_EQUAL_UINT8(0, c.g);
        TEST_ASSERT_EQUAL_UINT8(0, c.b);
    }
    Rgb8 fire = heatRamp(0, 0x41);          // one past the seam: mid branch resumes
    TEST_ASSERT_EQUAL_UINT8(255, fire.r); TEST_ASSERT_EQUAL_UINT8(4, fire.g);
}

void test_heat_ramp_upper_seam_drops_to_mid_on_purpose() {
    // t192==0x80 stays in the MID branch with ramp==0: pure red in Fire and
    // Ember, blue in Plasma and Ice. Do not "fix" this to the high branch.
    Rgb8 fire = heatRamp(0, 0x80);
    TEST_ASSERT_EQUAL_UINT8(255, fire.r); TEST_ASSERT_EQUAL_UINT8(0, fire.g); TEST_ASSERT_EQUAL_UINT8(0, fire.b);
    Rgb8 ice = heatRamp(3, 0x80);
    TEST_ASSERT_EQUAL_UINT8(0, ice.r);   TEST_ASSERT_EQUAL_UINT8(0, ice.g);   TEST_ASSERT_EQUAL_UINT8(255, ice.b);
    Rgb8 ember = heatRamp(1, 0x80);
    TEST_ASSERT_EQUAL_UINT8(0, ember.r); TEST_ASSERT_EQUAL_UINT8(0, ember.g); TEST_ASSERT_EQUAL_UINT8(0, ember.b);
    Rgb8 hot = heatRamp(0, 0x81);           // one past: high branch resumes
    TEST_ASSERT_EQUAL_UINT8(255, hot.r); TEST_ASSERT_EQUAL_UINT8(255, hot.g); TEST_ASSERT_EQUAL_UINT8(4, hot.b);
}

// --- brightToRaw -------------------------------------------------------------

void test_bright_to_raw_zero_is_off() {
    TEST_ASSERT_EQUAL_UINT8(0, brightToRaw(0));
}

void test_bright_to_raw_full_is_255() {
    TEST_ASSERT_EQUAL_UINT8(255, brightToRaw(100));
}

void test_bright_to_raw_low_clamps_to_floor() {
    // 0.05^2.2*255+0.5 ≈ 0.85 → truncates to 0 → clamped up to BRIGHT_FLOOR,
    // the minimum stable PWM value on WS2812B.
    TEST_ASSERT_EQUAL_UINT8(BRIGHT_FLOOR, brightToRaw(5));
}

void test_bright_to_raw_is_monotonic() {
    for (int b = 1; b < 100; b++)
        TEST_ASSERT_TRUE(brightToRaw((uint8_t)(b + 1)) >= brightToRaw((uint8_t)b));
}

// =============================================================================
//  Fire algorithm — convectHeat / coolBand / coolMaxFor from fire_math.h,
//  the functions fire.cpp runs (fireEffect, recalcCooling).
// =============================================================================

void test_convect_uniform_field_stays_uniform() {
    // The Q8 weights sum to exactly 1, so a flat field neither heats nor cools.
    for (int v = 0; v < 256; v++)
        TEST_ASSERT_EQUAL_UINT8(v, convectHeat((uint8_t)v, (uint8_t)v));
}

void test_convect_weights_the_nearer_row_more() {
    TEST_ASSERT_EQUAL_UINT8(160, convectHeat(200, 100));   // 200*0.602 + 100*0.398
    TEST_ASSERT_EQUAL_UINT8(139, convectHeat(100, 200));
    TEST_ASSERT_TRUE(convectHeat(255, 0) > convectHeat(0, 255));
}

void test_convect_stays_between_its_inputs_and_is_monotonic() {
    for (int a = 0; a < 256; a++)
        for (int b = 0; b < 256; b++) {
            const uint8_t r = convectHeat((uint8_t)a, (uint8_t)b);
            TEST_ASSERT_TRUE(r >= (a < b ? a : b) && r <= (a > b ? a : b));
            if (a < 255) TEST_ASSERT_TRUE(convectHeat((uint8_t)(a + 1), (uint8_t)b) >= r);
            if (b < 255) TEST_ASSERT_TRUE(convectHeat((uint8_t)a, (uint8_t)(b + 1)) >= r);
        }
}

void test_cool_band_centred_on_setting_and_clamped_at_both_ends() {
    CoolBand b = coolBand(COOLING_DEFAULT);
    TEST_ASSERT_EQUAL_UINT8(COOLING_DEFAULT - COOLING_VARIANCE, b.lo);
    TEST_ASSERT_EQUAL_UINT8(COOLING_DEFAULT + COOLING_VARIANCE, b.hi);
    b = coolBand(COOLING_VARIANCE - 1);
    TEST_ASSERT_EQUAL_UINT8(0, b.lo);               // no uint8 underflow
    b = coolBand(250);
    TEST_ASSERT_EQUAL_UINT8(255, b.hi);             // no uint8 overflow
}

void test_cool_band_is_never_empty() {
    // recalcCooling() takes esp_random() % (hi - lo): a zero width would trap.
    for (int c = 0; c < 256; c++) {
        const CoolBand b = coolBand((uint8_t)c);
        TEST_ASSERT_TRUE(b.hi > b.lo);
        TEST_ASSERT_TRUE(b.hi - b.lo >= COOLING_VARIANCE);
    }
}

void test_cool_max_has_a_floor_and_grows_with_the_draw() {
    TEST_ASSERT_EQUAL_UINT8(COOLING_ROW_BIAS, coolMaxFor(0));
    for (uint32_t d = 1; d < 255; d++)
        TEST_ASSERT_TRUE(coolMaxFor(d) >= coolMaxFor(d - 1));
    // The strongest setting's ceiling still fits random8()'s range with room to spare.
    const CoolBand top = coolBand(COOLING_MAX);
    TEST_ASSERT_TRUE(coolMaxFor(top.hi - 1) < 128);
}

void test_higher_cooling_setting_raises_every_row_ceiling() {
    const CoolBand lo = coolBand(COOLING_MIN), hi = coolBand(COOLING_MAX);
    TEST_ASSERT_TRUE(coolMaxFor(hi.lo) > coolMaxFor(lo.hi - 1));
}

void test_spark_base_rows_within_grid() {
    // Sparks must only touch the bottom SPARK_BASE_ROWS rows; must be within [0, ROWS).
    TEST_ASSERT_LESS_THAN(ROWS, SPARK_BASE_ROWS);
}

void test_spark_heat_range_positive() {
    // random8(SPARK_INTENSITY - SPARK_MIN_VARIANCE, SPARK_INTENSITY) must have lo < hi.
    const int lo = SPARK_INTENSITY - SPARK_MIN_VARIANCE;  // 240-40 = 200
    TEST_ASSERT_GREATER_THAN(0, lo);
    TEST_ASSERT_LESS_THAN(SPARK_INTENSITY, lo);
}

// --- Overlay bars (boot, OTA) ------------------------------------------------
// The bars used to read contrast-shaped palette entries (192, 200, 240), which
// landed on the 0x80 seam and went black in Ember at contrast 69-70 (boot) and
// 80-82 (OTA fill). They now take fixed heatRamp inputs, so no contrast can
// move them; these pin that every theme lights them and the default look stays.

static const uint8_t OVERLAY_T192[] = {BOOT_BAR_T192, OTA_BAR_FILL_T192, OTA_BAR_TIP_T192};

void test_overlay_bars_are_lit_in_every_theme() {
    for (uint8_t t : OVERLAY_T192) {
        TEST_ASSERT_TRUE(t < 192);                  // heatRamp's input range
        TEST_ASSERT_TRUE((t & 0x3F) != 0);          // off the seams, where ramp wraps to 0
        for (uint8_t th = 0; th < THEME_COUNT; th++) {
            const Rgb8 c = heatRamp(th, t);
            TEST_ASSERT_TRUE_MESSAGE(c.r + c.g + c.b >= 60, "overlay bar too dark to see");
        }
    }
}

void test_overlay_bars_look_unchanged_at_default_contrast() {
    static const int OLD_IDX[] = {192, 200, 240};
    const float power = palettePower(CONTRAST_DEFAULT);
    for (uint8_t th = 0; th < THEME_COUNT; th++)
        for (int k = 0; k < 3; k++) {
            const Rgb8 now = heatRamp(th, OVERLAY_T192[k]);
            const Rgb8 was = heatRamp(th, paletteT192(power, OLD_IDX[k]));
            TEST_ASSERT_EQUAL_UINT8(was.r, now.r);
            TEST_ASSERT_EQUAL_UINT8(was.g, now.g);
            TEST_ASSERT_EQUAL_UINT8(was.b, now.b);
        }
}

// --- Blend 0 warm-up ---------------------------------------------------------

void test_effective_blend_lifts_only_blend_zero_and_only_during_warm_up() {
    TEST_ASSERT_EQUAL_UINT8(BLEND_DEFAULT, effectiveBlend(0, 0));
    TEST_ASSERT_EQUAL_UINT8(BLEND_DEFAULT, effectiveBlend(0, FIRE_WARMUP_FRAMES - 1));
    TEST_ASSERT_EQUAL_UINT8(0, effectiveBlend(0, FIRE_WARMUP_FRAMES));
    TEST_ASSERT_EQUAL_UINT8(0, effectiveBlend(0, 0xFFFF));
    for (int ui = 1; ui < 256; ui++)
        for (int f = 0; f <= FIRE_WARMUP_FRAMES + 1; f++)
            TEST_ASSERT_EQUAL_UINT8(ui, effectiveBlend((uint8_t)ui, (uint16_t)f));
}

void test_fire_blend_step_is_effective_blend_then_a_saturating_count() {
    // Exhaustive: the blend is read before the count advances, and the count
    // stops at FIRE_WARMUP_FRAMES so it can never wrap back into a warm-up.
    uint32_t mismatches = 0;
    for (int ui = 0; ui < 256; ui++)
        for (uint32_t f = 0; f <= 0xFFFF; f++) {
            uint16_t frames = (uint16_t)f;
            const uint8_t  blend = fireBlendStep((uint8_t)ui, frames);
            const uint16_t next  = (f < FIRE_WARMUP_FRAMES) ? (uint16_t)(f + 1) : (uint16_t)f;
            if (blend != effectiveBlend((uint8_t)ui, (uint16_t)f) || frames != next) mismatches++;
        }
    TEST_ASSERT_EQUAL_UINT32(0, mismatches);
}

void test_blend_zero_replaces_the_overlay_frame_then_freezes_the_flames() {
    // A pixel left holding the boot bar; the flames want something else.
    // fireEffect() zeroes its counter on every overlay frame, then takes one
    // fireBlendStep() per fire frame.
    const Rgb8 bar  = heatRamp(1, BOOT_BAR_T192);
    const Rgb8 fire = {180, 20, 0};
    Rgb8 px = bar;
    uint16_t frames = 0;
    for (int i = 0; i < FIRE_WARMUP_FRAMES; i++) {
        const uint8_t b = fireBlendStep(0, frames);
        TEST_ASSERT_EQUAL_UINT8(BLEND_DEFAULT, b);
        px = {nblendChannel(px.r, fire.r, b), nblendChannel(px.g, fire.g, b), nblendChannel(px.b, fire.b, b)};
    }
    // Integer nblend stalls once a step rounds to nothing: within 256/amount.
    const uint8_t stall = 256 / BLEND_DEFAULT + 1;
    TEST_ASSERT_UINT8_WITHIN(stall, fire.r, px.r);
    TEST_ASSERT_UINT8_WITHIN(stall, fire.g, px.g);
    TEST_ASSERT_UINT8_WITHIN(stall, fire.b, px.b);
    const Rgb8 frozen = px;
    for (int i = 0; i < 100; i++) {
        const uint8_t b = fireBlendStep(0, frames);
        TEST_ASSERT_EQUAL_UINT8(0, b);
        px = {nblendChannel(px.r, 0, b), nblendChannel(px.g, 0, b), nblendChannel(px.b, 0, b)};
    }
    TEST_ASSERT_EQUAL_UINT8(frozen.r, px.r);
    TEST_ASSERT_EQUAL_UINT8(frozen.g, px.g);
    TEST_ASSERT_EQUAL_UINT8(frozen.b, px.b);
    frames = 0;
    TEST_ASSERT_EQUAL_UINT8(BLEND_DEFAULT, fireBlendStep(0, frames));
}

// --- The fire step for either random source (fireStep, windRetarget) -----------

// FX_FIRE as fire.cpp had it before fireStep() existed: updateWind() and steps
// 1-3 of fireEffect(), statement for statement, on FastLED's random8(), qsub8()
// and qadd8(). This is the reference FX_FIRE must keep matching; it is not to
// be edited along with fire_math.h.
struct FireBeforeTheSplit {
    FastLedRandom fl;
    uint8_t  heat[ROWS][COLUMNS] = {};
    float    windDir[ROWS] = {}, windTarget[ROWS] = {};
    uint32_t lastWindChange = 0;

    void updateWind(uint32_t now) {
        if (now - lastWindChange > WIND_CHANGE_INTERVAL) {
            for (int y = 0; y < ROWS; y++)
                windTarget[y] = (fl.random8(100) < WIND_PULSE_PROBABILITY)
                    ? (float)((int)fl.random8(2 * WIND_MAX_STRENGTH + 1) - WIND_MAX_STRENGTH)
                    : 0.0f;
            lastWindChange = now;
        }
        for (int y = 0; y < ROWS; y++)
            windDir[y] += (windTarget[y] - windDir[y]) * WIND_LERP_ALPHA;
    }

    void step(const uint8_t coolSnap[ROWS], uint8_t sparking, int stirAt) {
        for (int y = 0; y < ROWS; y++) {
            const uint8_t cmax = coolSnap[y];
            for (int x = 0; x < COLUMNS; x++) {
                if (y * COLUMNS + x == stirAt)
                    for (int k = 0; k < FIRE_RNG_STIR_DRAWS; k++) (void)fl.random8();
                heat[y][x] = qsub8(heat[y][x], fl.random8(cmax));
            }
        }
        for (int y = ROWS - 1; y > 0; y--) {
            const int wind = (int)lroundf(windDir[y]);
            const int y1   = y - 1, y2 = (y >= 2) ? y - 2 : 0;
            for (int x = 0; x < COLUMNS; x++) {
                int nx = x + wind;
                if (nx >= COLUMNS) nx -= COLUMNS;
                else if (nx < 0)   nx += COLUMNS;
                heat[y][x] = convectHeat(heat[y1][nx], heat[y2][nx]);
            }
        }
        for (int x = 0; x < COLUMNS; x++) {
            if (fl.random8() < sparking) {
                uint8_t y = fl.random8(SPARK_BASE_ROWS);
                heat[y][x] = qadd8(heat[y][x], fl.random8(SPARK_INTENSITY - SPARK_MIN_VARIANCE, SPARK_INTENSITY));
            }
        }
    }
};

void test_fire_step_on_random8_is_the_fire_it_replaced_bit_for_bit() {
    // Every setting of cooling and sparking the sliders reach, a stir at every
    // kind of cell (first, last, any), and frames that run a tick late.
    const uint8_t coolings[]  = {COOLING_DEFAULT, COOLING_MIN, COOLING_MAX, 90};
    const uint8_t sparkings[] = {SPARKING_DEFAULT, SPARKING_MAX, SPARKING_MIN, 120};
    long compared = 0, mismatches = 0, stirs = 0;
    for (uint16_t seed : {(uint16_t)1337, (uint16_t)0, (uint16_t)54321}) {
        FireBeforeTheSplit was;
        was.fl.seed = seed;
        FastLedRandom fl;
        fl.seed = seed;
        Lcg8      rng{fl};
        HeatField heat = {};
        float     windDir[ROWS] = {}, windTarget[ROWS] = {};
        uint8_t   coolSnap[ROWS];
        uint32_t  ms = 0, lastWind = 0, lastStir = 0, lastCool = 0;
        Xoshiro128 hw = Xoshiro128::seeded(seed, 1, 2, 3);
        int segment = 0;
        bool profile = false;
        for (int f = 0; f < 5000; f++) {
            if (!profile || ms - lastCool > COOLING_RECALC_INTERVAL_MS) {
                const CoolBand band = coolBand(coolings[segment % 4]);
                for (int y = 0; y < ROWS; y++) coolSnap[y] = coolMaxFor(band.lo + hw.next() % (uint32_t)(band.hi - band.lo));
                lastCool = ms;
                profile = true;
                segment++;
            }
            const uint8_t sparking = sparkings[(f / 700) % 4];
            int stirAt = FIRE_NO_STIR;
            if (ms - lastStir > FIRE_RNG_STIR_MS) {
                stirAt = (stirs % 3 == 0) ? 0 : (stirs % 3 == 1) ? ROWS * COLUMNS - 1 : (int)(hw.next() % (uint32_t)(ROWS * COLUMNS));
                lastStir = ms;
                stirs++;
            }

            was.updateWind(ms);
            was.step(coolSnap, sparking, stirAt);

            if (ms - lastWind > WIND_CHANGE_INTERVAL) { windRetarget(windTarget, rng); lastWind = ms; }
            windEase(windDir, windTarget);
            fireStep(heat, coolSnap, windDir, sparking, stirAt, rng);

            compared++;
            if (memcmp(heat, was.heat, sizeof(heat)) || memcmp(windDir, was.windDir, sizeof(windDir))
                || memcmp(windTarget, was.windTarget, sizeof(windTarget)) || fl.seed != was.fl.seed)
                mismatches++;
            ms += FIRE_MODEL_FRAME_MS + (hw.next() % 77 == 0);
        }
        // The run did something: a fire is burning and the wind has blown.
        int lit = 0, windy = 0;
        for (int y = 0; y < ROWS; y++) {
            windy += windDir[y] != 0.0f;
            for (int x = 0; x < COLUMNS; x++) lit += heat[y][x] > 0;
        }
        TEST_ASSERT_GREATER_THAN(100, lit);
        TEST_ASSERT_GREATER_THAN(5, windy);
    }
    TEST_ASSERT_EQUAL(15000, compared);
    TEST_ASSERT_GREATER_THAN(60, stirs);
    TEST_ASSERT_EQUAL(0, mismatches);
}

void test_fire_step_discards_the_stir_draws_before_that_cell_and_nowhere_else() {
    // The stir is FIRE_RNG_STIR_DRAWS extra draws: the sequence after the frame
    // is that many values further on, whichever cell it lands on.
    const uint8_t coolSnap[ROWS] = {};   // below(0) still takes a draw, as random8(0) does
    const float   still[ROWS] = {};
    for (int stirAt : {FIRE_NO_STIR, 0, 377, ROWS * COLUMNS - 1, ROWS * COLUMNS}) {
        FastLedRandom fl, plain;
        Lcg8 rng{fl};
        HeatField heat = {};
        fireStep(heat, coolSnap, still, 0, stirAt, rng);
        const bool stirs = stirAt >= 0 && stirAt < ROWS * COLUMNS;
        for (int i = 0; i < ROWS * COLUMNS + COLUMNS + (stirs ? FIRE_RNG_STIR_DRAWS : 0); i++) plain.random8();
        TEST_ASSERT_EQUAL_UINT16(plain.seed, fl.seed);
    }
}

void test_xoshiro128_is_the_published_generator() {
    // xoshiro128** from state {1, 2, 3, 4}: the reference implementation's output.
    Xoshiro128 rng = Xoshiro128::seeded(1, 2, 3, 4);
    const uint32_t expected[] = {11520u, 0u, 5927040u, 70819200u, 2031721883u,
                                 1637235492u, 1287239034u, 3734860849u, 3729100597u, 4258142804u};
    for (uint32_t want : expected) TEST_ASSERT_EQUAL_UINT32(want, rng.next());
    // An all-zero state would return zero for ever.
    Xoshiro128 zero = Xoshiro128::seeded(0, 0, 0, 0);
    uint32_t any = 0;
    for (int i = 0; i < 8; i++) any |= zero.next();
    TEST_ASSERT_NOT_EQUAL(0, any);
}

static FireLook averageLook(bool tongues, int seeds, long frames, uint8_t sparking = SPARKING_DEFAULT) {
    FireLook sum;
    for (int s = 0; s < seeds; s++) {
        FireLook one;
        if (tongues) {
            TongueModel model(Xoshiro128::seeded(0x1234567u + s, 0x89ABCDEFu, 0x0F1E2D3Cu, 0x4B5A6978u * (s + 1)), 100 + s);
            model.sparking = sparking;
            one = fireLook(model, 400, frames);
        } else {
            FastLedRandom fl;
            fl.seed = (uint16_t)(1337 + 7919 * s);
            Lcg8 rng{fl};
            FireModel<Lcg8> model(rng, 100 + s, true);
            model.sparking = sparking;
            one = fireLook(model, 400, frames);
        }
        sum.mean         += one.mean / seeds;
        sum.columnSpread += one.columnSpread / seeds;
        sum.nyquist      += one.nyquist / seeds;
        sum.checker      += one.checker / seeds;
        sum.nyquistBase  += one.nyquistBase / seeds;
        sum.checkerBase  += one.checkerBase / seeds;
        sum.change       += one.change / seeds;
        sum.rough        += one.rough / seeds;
        sum.roughBase    += one.roughBase / seeds;
        sum.height       += one.height / seeds;
        sum.combBed      += one.combBed / seeds;
        sum.darkBed      += one.darkBed / seeds;
    }
    return sum;
}

void test_tongue_step_is_the_studied_model_bit_for_bit() {
    // tongueFireStep() and tongueSway() against the frozen model (variant Z with
    // its sway), both on the same generator from the same state, compared after
    // every frame: heat, shown field, profile, gust, sway and generator. Every
    // cooling and sparking extreme (and the bed's knee at 25), gusts of both
    // signs, eased and fractional, and whole-column ones.
    const uint8_t coolings[]  = {COOLING_DEFAULT, COOLING_MIN, COOLING_MAX, 90};
    const uint8_t sparkings[] = {SPARKING_DEFAULT, SPARKING_MAX, SPARKING_MIN, 24, 25, 120, 1};
    const int16_t forced[]    = {TONGUE_GUST_MAX, -TONGUE_GUST_MAX, 0};
    long compared = 0, mismatches = 0, burning = 0, leftward = 0, rightward = 0, bent = 0;
    for (uint32_t seed : {1u, 0xBADC0DEu, 77777u}) {
        TongueBytes rng;
        rng.x = Xoshiro128::seeded(seed, 11, 22, 33);
        frozen::TfBytes was;
        was.x = rng.x;
        static TongueFireState state;
        static frozen::TongueFireState model;
        state = TongueFireState();
        model = frozen::TongueFireState();
        Xoshiro128 hw = Xoshiro128::seeded(seed, 5, 6, 7);
        HeatField heat = {}, modelHeat = {}, shown = {}, modelShown = {};
        uint8_t coolSnap[ROWS], modelCool[ROWS];
        for (int f = 0; f < 5000; f++) {
            if (f % 200 == 0) {
                const CoolBand band = coolBand(coolings[(f / 200) % 4]);
                for (int y = 0; y < ROWS; y++) {
                    const uint32_t draw = band.lo + hw.next() % (uint32_t)(band.hi - band.lo);
                    coolSnap[y]  = tongueCoolMaxFor(draw);
                    modelCool[y] = frozen::tfCoolMax(draw);
                }
            }
            if (f % 77 == 0) { tongueGustRetarget(state, rng); frozen::tfWindRetarget(model, was); }
            if (f % 1000 == 500) state.gustTarget = model.gustTarget = forced[(f / 1000) % 3];
            const uint8_t sparking = sparkings[(f / 300) % 7];
            tongueFireStep(heat, coolSnap, sparking, state, rng);
            tongueSway(heat, shown, state, rng);
            frozen::tongueFireStep(modelHeat, modelCool, sparking, model, was);
            frozen::tfSway(modelHeat, modelShown, model, was);
            int lit = 0;
            for (int y = 0; y < ROWS; y++) for (int x = 0; x < COLUMNS; x++) lit += heat[y][x] > 0;
            burning   += lit > 100;
            leftward  += state.gust < 0;
            rightward += state.gust > 0;
            bent      += memcmp(heat, shown, sizeof(heat)) != 0;
            compared++;
            if (memcmp(heat, modelHeat, sizeof(heat)) || memcmp(shown, modelShown, sizeof(shown))
                || memcmp(coolSnap, modelCool, sizeof(coolSnap))
                || memcmp(state.ca, model.ca, sizeof(state.ca)) || memcmp(state.cb, model.cb, sizeof(state.cb))
                || state.gust != model.gust || state.gustTarget != model.gustTarget
                || memcmp(state.sway, model.sw, sizeof(state.sway)) || memcmp(state.swayVel, model.swv, sizeof(state.swayVel))
                || memcmp(rng.x.s, was.x.s, sizeof(rng.x.s)) || rng.buf != was.buf || rng.left != was.left)
                mismatches++;
        }
    }
    TEST_ASSERT_EQUAL(15000, compared);
    TEST_ASSERT_GREATER_THAN(10000, burning);
    TEST_ASSERT_GREATER_THAN(1000, leftward);
    TEST_ASSERT_GREATER_THAN(1000, rightward);
    TEST_ASSERT_GREATER_THAN(10000, bent);
    TEST_ASSERT_EQUAL(0, mismatches);
}

void test_tongue_sway_reaches_the_tube_both_ways_and_never_wraps_twice() {
    // The oscillators stay within their clamp, swing both ways, and the largest
    // shift the clamp allows stays under a tube's width, which tongueWrap()
    // (one wrap) relies on.
    static TongueFireState s;
    s = TongueFireState();
    TongueBytes rng;
    rng.x = Xoshiro128::seeded(3, 1, 4, 1);
    static HeatField heat, shown;
    int lo[TONGUE_SWAY_COEFS] = {}, hi[TONGUE_SWAY_COEFS] = {};
    for (int f = 0; f < 20000; f++) {
        tongueSway(heat, shown, s, rng);
        for (int k = 0; k < TONGUE_SWAY_COEFS; k++) {
            if (s.sway[k] < lo[k]) lo[k] = s.sway[k];
            if (s.sway[k] > hi[k]) hi[k] = s.sway[k];
        }
    }
    for (int k = 0; k < TONGUE_SWAY_COEFS; k++) {
        TEST_ASSERT_TRUE(lo[k] < -40 && hi[k] > 40);
        TEST_ASSERT_TRUE(lo[k] >= -TONGUE_SWAY_COEF_MAX && hi[k] <= TONGUE_SWAY_COEF_MAX);
    }
    const int bMax = (TONGUE_SWAY_COEF_MAX * 127 + 2 * TONGUE_SWAY_COEF_MAX * 127
                      + ((2 * TONGUE_SWAY_COEF_MAX * 127 * TONGUE_SWAY_M2_Q8) >> 8)) >> 7;
    int gMax = 0;
    for (int y = 0; y < ROWS; y++) {
        const int g = (TONGUE_SWAY_GAIN_BASE * (ROWS - y) + TONGUE_SWAY_GAIN_TOP * y) / ROWS * y / ROWS;
        if (g > gMax) gMax = g;
    }
    TEST_ASSERT_TRUE(((bMax * gMax) >> 16) + 1 < COLUMNS);
}

// Bends, in columns: the sideways shift that best matches a 5-column window of row
// y + 4 to row y (SSD, -2..2 in 1/8 steps), wherever both hold a flame, and how
// much that shift changes from rows y..y+4 to rows y+4..y+8. A straight tongue,
// leaning or not, keeps its shift; a curved one changes it.
struct BendLook { double change = 0; long n = 0; };
static void addBends(BendLook &look, const Rgb8 frame[ROWS][COLUMNS]) {
    double L[ROWS][COLUMNS], shift[ROWS][COLUMNS];
    bool ok[ROWS][COLUMNS] = {};
    for (int y = 0; y < ROWS; y++) for (int x = 0; x < COLUMNS; x++) L[y][x] = fireLuma(frame[y][x]);
    for (int y = 2; y <= 14; y += 2)
        for (int xc = 0; xc < COLUMNS; xc++) {
            double m0 = 0, m1 = 0;
            for (int d = -2; d <= 2; d++) { m0 += L[y][(xc + d + COLUMNS) % COLUMNS]; m1 += L[y + 4][(xc + d + COLUMNS) % COLUMNS]; }
            if (m0 < 200 || m1 < 200) continue;
            double best = 1e30;
            for (int k = -16; k <= 16; k++) {
                double e = 0;
                for (int d = -2; d <= 2; d++) {
                    const double xs = xc + d + k / 8.0, fl = floor(xs), fr = xs - fl;
                    const int a = (((int)fl % COLUMNS) + COLUMNS) % COLUMNS, b = (a + 1) % COLUMNS;
                    const double dd = L[y + 4][a] * (1 - fr) + L[y + 4][b] * fr - L[y][(xc + d + COLUMNS) % COLUMNS];
                    e += dd * dd;
                }
                if (e < best) { best = e; shift[y][xc] = k / 8.0; }
            }
            ok[y][xc] = true;
        }
    for (int y = 2; y <= 10; y += 2)
        for (int x = 0; x < COLUMNS; x++)
            if (ok[y][x] && ok[y + 4][x]) { look.change += fabs(shift[y + 4][x] - shift[y][x]); look.n++; }
}

void test_tongues_bend_and_the_bends_rise() {
    // The same run seen twice: the heat tongueFireStep() leaves (tongues straight
    // or leaning with the gust) and the field tongueSway() shows, both through
    // the palette and the same blend. The study (50,000 frames, 6 seeds, the
    // like measure over rows 2..22 of the blended frames): 0.41 columns for variant Z, 0.74
    // with the sway. Here 2 seeds x 1,500 frames (0.40 and 0.73); held to 1.6x.
    BendLook straight, swayed;
    static Rgb8 unswayed[ROWS][COLUMNS];
    for (int s = 0; s < 2; s++) {
        static TongueModel model(Xoshiro128::seeded(1, 2, 3, 4), 0);
        model = TongueModel(Xoshiro128::seeded(0x5EED + s, 0x89ABCDEFu, 0x0F1E2D3Cu, 0x4B5A6978u), 200 + s);
        memset(unswayed, 0, sizeof(unswayed));
        for (int f = 0; f < 1900; f++) {
            model.frame();
            for (int y = 0; y < ROWS; y++)
                for (int x = 0; x < COLUMNS; x++) {
                    const Rgb8 c = model.pal[model.heat[y][x]];
                    Rgb8 &px = unswayed[y][x];
                    px = {nblendChannel(px.r, c.r, model.blend), nblendChannel(px.g, c.g, model.blend), nblendChannel(px.b, c.b, model.blend)};
                }
            if (f < 400 || f % 3) continue;
            addBends(straight, unswayed);
            addBends(swayed, model.rgb);
        }
    }
    TEST_ASSERT_GREATER_THAN(2000, straight.n);
    TEST_ASSERT_GREATER_THAN(2000, swayed.n);
    const double a = straight.change / straight.n, b = swayed.change / swayed.n;
    printf("tongue bends: straight %.3f, swayed %.3f columns\n", a, b);
    TEST_ASSERT_TRUE(b > 1.6 * a);
}

void test_tongue_mode_table_is_the_modulo_it_replaced() {
    for (int k = 0; k < TONGUE_MODES; k++)
        for (int x = 0; x < COLUMNS; x++) {
            const int i = ((TONGUE_K_LO + k) * x) % COLUMNS;
            TEST_ASSERT_EQUAL_INT8(frozen::TF_COS[i], TONGUE_MODE_COS[k][x]);
            TEST_ASSERT_EQUAL_INT8(frozen::TF_SIN[i], TONGUE_MODE_SIN[k][x]);
        }
}

void test_tongues_are_as_bright_and_as_tall_as_the_fire() {
    // The study at defaults (the swayed tongues against the fire, effects.md):
    // mean luminance 43.31 / 42.97, flame height 17.99 / 18.04 rows. Here 3 seeds
    // x 3,000 frames (43.41 / 44.50, 18.03 / 18.44): one seed's sd is ~1.6
    // luminance and ~0.5 rows.
    const FireLook fire = averageLook(false, 3, 3000), tongues = averageLook(true, 3, 3000);
    TEST_ASSERT_FLOAT_WITHIN((float)(0.06 * fire.mean), (float)fire.mean, (float)tongues.mean);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, (float)fire.height, (float)tongues.height);
    TEST_ASSERT_TRUE(tongues.change > 1.5);
}

void test_tongues_have_no_column_comb_at_the_base() {
    // Alternating columns over the bottom 5 rows, |mean of L·(-1)^x|: 12.85 for
    // the fire, 0.89 for the tongues in the study. Held to under a quarter.
    const FireLook fire = averageLook(false, 3, 3000), tongues = averageLook(true, 3, 3000);
    TEST_ASSERT_TRUE(tongues.combBed < 0.25 * fire.combBed);
}

void test_tongues_burn_on_an_ember_bed_that_goes_out_with_sparking() {
    // Bottom 5 rows below luminance 8: ~10 % of the fire's pixels, none of the
    // tongues' at defaults (study: 0.00 %).
    const FireLook tongues = averageLook(true, 3, 3000);
    TEST_ASSERT_TRUE(tongues.darkBed < 0.002);
    // Sparking 0 feeds neither sparks nor the bed: the fire dies out.
    TongueModel model(Xoshiro128::seeded(9, 8, 7, 6), 42);
    for (int f = 0; f < 600; f++) model.frame();
    model.sparking = 0;
    for (int f = 0; f < 600; f++) model.frame();
    int lit = 0;
    for (int y = 0; y < ROWS; y++) for (int x = 0; x < COLUMNS; x++) lit += model.heat[y][x] > 0;
    TEST_ASSERT_EQUAL(0, lit);
}

void test_tongue_gust_ends_on_its_target() {
    for (int from = -TONGUE_GUST_MAX; from <= TONGUE_GUST_MAX; from++)
        for (int to = -TONGUE_GUST_MAX; to <= TONGUE_GUST_MAX; to += 8) {
            int16_t g = (int16_t)from;
            for (int f = 0; f < 60; f++) {
                const int16_t next = tongueGustEase(g, (int16_t)to);
                TEST_ASSERT_TRUE(abs(to - next) < abs(to - g) || next == to);   // never overshoots or stalls
                g = next;
            }
            TEST_ASSERT_EQUAL(to, g);
        }
}

void test_tongue_gust_blows_both_ways_and_rests_half_the_time() {
    TongueBytes rng;
    rng.x = Xoshiro128::seeded(7, 7, 7, 7);
    TongueFireState s;
    const int steps = 2 * TONGUE_GUST_MAX / 8 + 1;
    long count[2 * TONGUE_GUST_MAX / 8 + 1] = {}, n = 200000;
    for (long i = 0; i < n; i++) {
        tongueGustRetarget(s, rng);
        TEST_ASSERT_TRUE(s.gustTarget >= -TONGUE_GUST_MAX && s.gustTarget <= TONGUE_GUST_MAX);
        TEST_ASSERT_EQUAL(0, s.gustTarget % 8);
        count[(s.gustTarget + TONGUE_GUST_MAX) / 8]++;
    }
    // A gust on ~WIND_PULSE_PROBABILITY % of the retargets (scale() of one byte,
    // so 128 of 256: exactly half), of any strength including 0.
    const double pulse = WIND_PULSE_PROBABILITY / 100.0;
    for (int k = 0; k < steps; k++) {
        const double want = (k == steps / 2) ? (1.0 - pulse) + pulse / steps : pulse / steps;
        TEST_ASSERT_FLOAT_WITHIN(0.006f, (float)want, (float)count[k] / (float)n);
    }
}

// =============================================================================
//  mqttResolveBright — ON/OFF brightness state machine
// =============================================================================

void test_mqtt_bright_only_mid() {
    MqttBrightDelta d = mqttResolveBright(true, false, nullptr, 50, 100, 30);
    TEST_ASSERT_EQUAL_INT(50, d.bright);
    TEST_ASSERT_EQUAL_INT(50, d.last_b);
}

void test_mqtt_bright_zero_does_not_update_last_b() {
    MqttBrightDelta d = mqttResolveBright(true, false, nullptr, 0, 100, 30);
    TEST_ASSERT_EQUAL_INT(0, d.bright);
    TEST_ASSERT_EQUAL_INT(30, d.last_b);  // not updated when cv==0
}

void test_mqtt_bright_clamped_high() {
    MqttBrightDelta d = mqttResolveBright(true, false, nullptr, 150, 100, 30);
    TEST_ASSERT_EQUAL_INT(BRIGHT_MAX, d.bright);
    TEST_ASSERT_EQUAL_INT(BRIGHT_MAX, d.last_b);
}

void test_mqtt_bright_clamped_low() {
    MqttBrightDelta d = mqttResolveBright(true, false, nullptr, -5, 80, 30);
    TEST_ASSERT_EQUAL_INT(0, d.bright);
    TEST_ASSERT_EQUAL_INT(30, d.last_b);  // clamped to 0, so last_b not updated
}

void test_mqtt_off_saves_cur_bright() {
    MqttBrightDelta d = mqttResolveBright(false, true, "OFF", 0, 80, 30);
    TEST_ASSERT_EQUAL_INT(0, d.bright);
    TEST_ASSERT_EQUAL_INT(80, d.last_b);  // saved curBright
}

void test_mqtt_off_cur_bright_zero_no_save() {
    MqttBrightDelta d = mqttResolveBright(false, true, "OFF", 0, 0, 30);
    TEST_ASSERT_EQUAL_INT(0, d.bright);
    TEST_ASSERT_EQUAL_INT(30, d.last_b);  // curBright==0: nothing to save
}

void test_mqtt_on_restores_last_b() {
    MqttBrightDelta d = mqttResolveBright(false, true, "ON", 0, 0, 50);
    TEST_ASSERT_EQUAL_INT(50, d.bright);
}

void test_mqtt_on_already_on_no_change() {
    MqttBrightDelta d = mqttResolveBright(false, true, "ON", 0, 30, 50);
    TEST_ASSERT_EQUAL_INT(-1, d.bright);  // curBright!=0: no-op
}

void test_mqtt_on_last_b_zero_uses_default() {
    MqttBrightDelta d = mqttResolveBright(false, true, "ON", 0, 0, 0);
    TEST_ASSERT_EQUAL_INT(BRIGHT_DEFAULT, d.bright);
}

void test_mqtt_b_and_off_saves_new_b_as_last_b() {
    // {b:80, state:"OFF"} — b processed first; last_b=80, then bright→0
    MqttBrightDelta d = mqttResolveBright(true, true, "OFF", 80, 50, 30);
    TEST_ASSERT_EQUAL_INT(0, d.bright);
    TEST_ASSERT_EQUAL_INT(80, d.last_b);  // b=80 wins over curBright=50
}

void test_mqtt_b_and_on_skips_on_restore() {
    // {b:80, state:"ON"} with lamp off — b sets bright directly; ON skips (hadB=true)
    MqttBrightDelta d = mqttResolveBright(true, true, "ON", 80, 0, 30);
    TEST_ASSERT_EQUAL_INT(80, d.bright);
    TEST_ASSERT_EQUAL_INT(80, d.last_b);
}

void test_mqtt_neither_b_nor_state() {
    MqttBrightDelta d = mqttResolveBright(false, false, nullptr, 0, 50, 30);
    TEST_ASSERT_EQUAL_INT(-1, d.bright);
    TEST_ASSERT_EQUAL_INT(30, d.last_b);
}

void test_mqtt_huge_b_is_full_brightness_not_off() {
    // {"b":1e10} / {"b":3000000000}: as<int>() gave 0 and switched the lamp off
    TEST_ASSERT_EQUAL_INT(BRIGHT_MAX, mqttClampBright(1e10f));
    TEST_ASSERT_EQUAL_INT(BRIGHT_MAX, mqttClampBright(3000000000.0f));
    MqttBrightDelta d = mqttResolveBright(true, false, nullptr, mqttClampBright(1e10f), 70, 70);
    TEST_ASSERT_EQUAL_INT(BRIGHT_MAX, d.bright);
    TEST_ASSERT_EQUAL_INT(BRIGHT_MAX, d.last_b);
}

void test_mqtt_number_from_text_accepts_decimal_numbers() {
    const char *ok[] = {"50", " 60.0 ", "-5", "+7", "1e2", ".5", "5.", "\t12\n", "1E+1", "007"};
    const float want[] = {50.f, 60.f, -5.f, 7.f, 100.f, .5f, 5.f, 12.f, 10.f, 7.f};
    for (size_t i = 0; i < sizeof(ok) / sizeof(ok[0]); i++) {
        float f = -999.f;
        TEST_ASSERT_TRUE_MESSAGE(mqttNumberFromText(ok[i], f), ok[i]);
        TEST_ASSERT_EQUAL_FLOAT(want[i], f);
    }
    float f = 0;
    TEST_ASSERT_TRUE(mqttNumberFromText("1e10", f));
    TEST_ASSERT_EQUAL_INT(BRIGHT_MAX, mqttClampBright(f));
    TEST_ASSERT_TRUE(mqttNumberFromText("-5", f));
    TEST_ASSERT_EQUAL_INT(BRIGHT_MIN, mqttClampBright(f));
}

void test_mqtt_number_from_text_rejects_everything_else() {
    const char *bad[] = {"", "   ", "abc", "50abc", "50 %", "0x32", "nan", "NaN", "inf", "-inf",
                         "infinity", "e5", "1e", "1e+", ".", "+", "-", "--5",
                         "5 5", "1,5", "1e5.0"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        float f = 42.f;
        TEST_ASSERT_FALSE_MESSAGE(mqttNumberFromText(bad[i], f), bad[i]);
        TEST_ASSERT_EQUAL_FLOAT(42.f, f);
    }
    float f = 42.f;
    TEST_ASSERT_FALSE(mqttNumberFromText(nullptr, f));
}

void test_mqtt_number_from_text_has_no_length_cap_and_saturates_above_float() {
    std::string longOk = "50." + std::string(100, '0');
    float f = 0;
    TEST_ASSERT_TRUE(mqttNumberFromText(longOk.c_str(), f));
    TEST_ASSERT_EQUAL_FLOAT(50.f, f);
    TEST_ASSERT_TRUE(mqttNumberFromText("1e39", f));
    TEST_ASSERT_EQUAL_INT(BRIGHT_MAX, mqttClampBright(f));
    TEST_ASSERT_TRUE(mqttNumberFromText("-1e39", f));
    TEST_ASSERT_EQUAL_INT(BRIGHT_MIN, mqttClampBright(f));
    // Beyond double range too: the JSON number 1e999 gives full brightness as well.
    TEST_ASSERT_TRUE(mqttNumberFromText("1e999", f));
    TEST_ASSERT_EQUAL_FLOAT(FLT_MAX, f);
    TEST_ASSERT_TRUE(mqttNumberFromText("-1e999", f));
    TEST_ASSERT_EQUAL_FLOAT(-FLT_MAX, f);
    TEST_ASSERT_TRUE(mqttNumberFromText("1e-99999", f));
    TEST_ASSERT_EQUAL_FLOAT(0.f, f);
    TEST_ASSERT_TRUE(mqttNumberFromText("0e999999999", f));
    TEST_ASSERT_EQUAL_FLOAT(0.f, f);
}

// The hand conversion against strtod() on random decimal text: the same
// brightness after the clamp always, and the same value to float precision
// wherever a parameter can land.
void test_mqtt_number_from_text_matches_strtod() {
    uint32_t seed = 12345;
    auto rnd = [&seed](uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % n; };
    for (int i = 0; i < 200000; i++) {
        std::string t;
        if (rnd(4) == 0) t += rnd(2) ? '-' : '+';
        const uint32_t intDigits = rnd(6), fracDigits = rnd(4) == 0 ? 0 : rnd(25);
        for (uint32_t k = 0; k < intDigits; k++) t += char('0' + rnd(10));
        if (fracDigits || !intDigits) { t += '.'; for (uint32_t k = 0; k < fracDigits + !intDigits; k++) t += char('0' + rnd(10)); }
        if (rnd(3) == 0) { t += rnd(2) ? 'e' : 'E'; if (rnd(2)) t += rnd(2) ? '-' : '+'; t += std::to_string(rnd(45)); }
        float f = 0;
        TEST_ASSERT_TRUE_MESSAGE(mqttNumberFromText(t.c_str(), f), t.c_str());
        const double d = strtod(t.c_str(), nullptr);
        const float  ref = d > FLT_MAX ? FLT_MAX : d < -FLT_MAX ? -FLT_MAX : (float)d;
        TEST_ASSERT_EQUAL_INT_MESSAGE(mqttClampBright(ref), mqttClampBright(f), t.c_str());
        if (fabs(d) <= 1000) TEST_ASSERT_FLOAT_WITHIN_MESSAGE(1e-4f, ref, f, t.c_str());
    }
}

// jsonNumber() on real ArduinoJson: what a firelamp/set value is taken for.
static bool jsonNum(const char *json, float &out) {
    JsonDocument doc;
    TEST_ASSERT_TRUE(!deserializeJson(doc, json));
    return jsonNumber(doc["b"], out);
}

void test_json_number_accepts_numbers_and_numeric_strings() {
    struct { const char *json; float want; } ok[] = {
        {"{\"b\":50}", 50.f}, {"{\"b\":60.0}", 60.f}, {"{\"b\":\"50\"}", 50.f},
        {"{\"b\":\"60.0\"}", 60.f}, {"{\"b\":\" 7 \"}", 7.f}, {"{\"b\":-5}", -5.f}};
    for (auto &c : ok) {
        float f = -999.f;
        TEST_ASSERT_TRUE_MESSAGE(jsonNum(c.json, f), c.json);
        TEST_ASSERT_EQUAL_FLOAT(c.want, f);
    }
    float f = 0;
    TEST_ASSERT_TRUE(jsonNum("{\"b\":1e10}", f));
    TEST_ASSERT_EQUAL_INT(BRIGHT_MAX, mqttClampBright(f));
    TEST_ASSERT_TRUE(jsonNum("{\"b\":\"1e10\"}", f));
    TEST_ASSERT_EQUAL_INT(BRIGHT_MAX, mqttClampBright(f));
}

void test_json_number_ignores_null_bool_containers_and_bad_strings() {
    const char *bad[] = {"{\"b\":null}", "{\"b\":true}", "{\"b\":false}", "{}", "{\"b\":[]}",
                         "{\"b\":{}}", "{\"b\":[5]}", "{\"b\":\"abc\"}", "{\"b\":\"\"}",
                         "{\"b\":\"50abc\"}", "{\"b\":\"nan\"}", "{\"b\":\"5\\u0000abc\"}"};
    for (auto *j : bad) {
        float f = 42.f;
        TEST_ASSERT_FALSE_MESSAGE(jsonNum(j, f), j);
        TEST_ASSERT_EQUAL_FLOAT(42.f, f);
    }
}

void test_mqtt_b_clamps_low_and_truncates() {
    TEST_ASSERT_EQUAL_INT(BRIGHT_MIN, mqttClampBright(-5.0f));
    TEST_ASSERT_EQUAL_INT(BRIGHT_MIN, mqttClampBright(-1e10f));
    TEST_ASSERT_EQUAL_INT(60, mqttClampBright(60.7f));
    TEST_ASSERT_EQUAL_INT(BRIGHT_MAX, mqttClampBright(250.0f));
}

// =============================================================================
//  Frame timing for /debug (frame_stats.h)
// =============================================================================

// One LEDTask iteration per frame as the fire and the bars run it: render, wait
// for the whole show, then the rest of the loop.
static uint32_t runFrames(FrameStats &s, uint32_t t, int n, uint8_t fxSlot,
                          uint32_t renderUs, uint32_t showUs, uint32_t idleUs) {
    for (int i = 0; i < n; i++) {
        s.addRender(fxSlot, t, t + renderUs);
        s.addShow(t + renderUs, t + renderUs + showUs);
        t += renderUs + showUs + idleUs;
    }
    return t;
}

// The lava, aurora and fireflies: each frame renders while the previous one is
// still being sent, and is handed over gapUs after that show ends.
static uint32_t runOverlappedFrames(FrameStats &s, uint32_t t, int n, uint8_t fxSlot,
                                    uint32_t renderUs, uint32_t showUs, uint32_t gapUs) {
    for (int i = 0; i < n; i++) {
        s.addRender(fxSlot, t + 1000, t + 1000 + renderUs);   // after the 1-tick delay, inside the show
        s.addShow(t, t + showUs);
        t += showUs + gapUs;
    }
    return t;
}

void test_us_ema_first_sample_is_the_average() {
    TEST_ASSERT_EQUAL_UINT32(0, usEmaValue(0));
    TEST_ASSERT_EQUAL_UINT32(1234, usEmaValue(usEmaAdd(0, 1234)));
}

void test_us_ema_weighs_one_frame_at_one_sixteenth() {
    const uint32_t steady = usEmaAdd(0, 1600);
    TEST_ASSERT_EQUAL_UINT32(1600 + (3200 - 1600) / (1 << FRAME_EMA_SHIFT), usEmaValue(usEmaAdd(steady, 3200)));
    TEST_ASSERT_EQUAL_UINT32(1600 - 1600 / (1 << FRAME_EMA_SHIFT), usEmaValue(usEmaAdd(steady, 0)));
}

// The plain `ema += (x - ema) / 16` stops at 985 on the way up to 1000 and at
// 1015 on the way down. A render time read off /debug has to be the real one.
void test_us_ema_settles_exactly_on_a_steady_input_from_both_sides() {
    for (uint32_t from : {1u, 100u, 5000u, 1000000u}) {
        uint32_t acc = usEmaAdd(0, from);
        for (int i = 0; i < 400; i++) acc = usEmaAdd(acc, 1000);
        TEST_ASSERT_EQUAL_UINT32(1000, usEmaValue(acc));
    }
}

void test_us_ema_stays_between_its_samples() {
    uint32_t acc = usEmaAdd(0, 900);
    for (int i = 0; i < 1000; i++) {
        acc = usEmaAdd(acc, (i & 1) ? 1100 : 900);
        TEST_ASSERT_TRUE(usEmaValue(acc) >= 900 && usEmaValue(acc) <= 1100);
    }
    TEST_ASSERT_UINT32_WITHIN(10, 1000, usEmaValue(acc));
}

void test_us_ema_clamps_instead_of_overflowing() {
    uint32_t acc = 0;
    for (int i = 0; i < 100; i++) {
        acc = usEmaAdd(acc, UINT32_MAX);
        TEST_ASSERT_EQUAL_UINT32(US_EMA_MAX, usEmaValue(acc));
    }
    for (int i = 0; i < 1000; i++) acc = usEmaAdd(acc, 2500);
    TEST_ASSERT_EQUAL_UINT32(2500, usEmaValue(acc));
}

void test_fps_is_derived_from_the_frame_period_in_tenths() {
    TEST_ASSERT_EQUAL_UINT32(0, fpsTenths(0));
    TEST_ASSERT_EQUAL_UINT32(10, fpsTenths(1000000));
    TEST_ASSERT_EQUAL_UINT32(400, fpsTenths(25000));
    TEST_ASSERT_EQUAL_UINT32(391, fpsTenths(25600));   // 39.06 rounds to 39.1
    TEST_ASSERT_EQUAL_UINT32(10 * US_PER_SECOND, fpsTenths(1));
}

void test_overlay_frames_count_toward_no_effect() {
    for (uint8_t fx = 0; fx < FX_COUNT; fx++) {
        TEST_ASSERT_EQUAL_UINT8(fx, frameFxSlot(false, fx));
        TEST_ASSERT_EQUAL_UINT8(FRAME_FX_NONE, frameFxSlot(true, fx));
    }
    TEST_ASSERT_EQUAL_UINT8(FRAME_FX_NONE, frameFxSlot(false, FX_COUNT));
    TEST_ASSERT_EQUAL_UINT8(FRAME_FX_NONE, frameFxSlot(false, 255));
    TEST_ASSERT_TRUE(FRAME_FX_NONE >= FX_COUNT);
}

void test_only_the_time_based_effects_render_during_the_show() {
    // Either fire advances one step per frame: overlapping it would shorten its
    // period and speed the flames up. Bars and the blank must be on the strip
    // before LEDTask goes on.
    TEST_ASSERT_FALSE(frameOverlapsShow(FX_FIRE));
    TEST_ASSERT_FALSE(frameOverlapsShow(FX_FIRE_TONGUES));
    TEST_ASSERT_TRUE(frameOverlapsShow(FX_LAVA));
    TEST_ASSERT_TRUE(frameOverlapsShow(FX_AURORA));
    TEST_ASSERT_TRUE(frameOverlapsShow(FX_FIREFLIES));
    TEST_ASSERT_FALSE(frameOverlapsShow(FRAME_FX_NONE));
    TEST_ASSERT_FALSE(frameOverlapsShow(255));
    int overlapped = 0;
    for (uint8_t fx = 0; fx < FX_COUNT; fx++) overlapped += frameOverlapsShow(fx);
    TEST_ASSERT_EQUAL_INT(FX_COUNT - 2, overlapped);
}

void test_restart_blank_is_acknowledged_only_after_black_frames_in_a_row() {
    // One black frame is not an answer: the driver can cut a frame short and
    // still report it sent (config.h, BLANK_ACK_FRAMES).
    TEST_ASSERT_TRUE(BLANK_ACK_FRAMES >= 2);
    uint8_t run = blackFrameRun(0, true);
    TEST_ASSERT_EQUAL_UINT8(1, run);
    TEST_ASSERT_TRUE(run < BLANK_ACK_FRAMES);
    // A lit frame in between starts the count over.
    run = blackFrameRun(run, false);
    TEST_ASSERT_EQUAL_UINT8(0, run);
    for (int sent = 1; sent <= BLANK_ACK_FRAMES; sent++) {
        run = blackFrameRun(run, true);
        TEST_ASSERT_EQUAL_INT(sent >= BLANK_ACK_FRAMES, run >= BLANK_ACK_FRAMES);
    }
    // The strip stays blanked through a whole portal upload, thousands of
    // frames: the count must not wrap back under the threshold.
    for (int i = 0; i < 2000; i++) {
        run = blackFrameRun(run, true);
        TEST_ASSERT_TRUE(run >= BLANK_ACK_FRAMES);
    }
    TEST_ASSERT_EQUAL_UINT8(0, blackFrameRun(run, false));
}

// ---- FrameHandOff: which task shows a frame, and in what order ---------------

// Writes down what send() asks of the hardware.
struct RecordingPort {
    std::string trace;
    bool        black = false;   // what the strip was sent, as StripPort::sentBlack() judges it
    int         acks = 0;
    void awaitShowTask()                   { trace += "await "; }
    void copyFrame()                       { trace += "copy "; }
    void keepLatchGap()                    { trace += "gap "; }
    void showInShowTask(bool afterOverlap) { trace += afterOverlap ? "task+gap " : "task "; }
    void showHere()                        { trace += "show "; }
    bool sentBlack()                       { trace += "black? "; return black; }
    void acknowledgeBlank()                { trace += "ack "; acks++; }
};

static std::string sendOne(FrameHandOff &h, RecordingPort &port, uint8_t fxSlot) {
    port.trace.clear();
    h.send(port, fxSlot);
    return port.trace;
}

// The fire's period is render + show rounded up to the tick. Sent through
// ShowTask, a fire frame paid a notification, two task switches and a semaphore
// on top, enough to cross a tick on a lamp whose render + show ends just
// short of one: every such frame 1 ms longer, a fire up to 4 % slower.
void test_a_serial_frame_is_shown_by_led_task_with_nothing_but_the_copy() {
    for (uint8_t fxSlot : {(uint8_t)FX_FIRE, (uint8_t)FX_FIRE_TONGUES, FRAME_FX_NONE}) {
        FrameHandOff h;
        RecordingPort port;
        for (int i = 0; i < 5; i++)
            TEST_ASSERT_EQUAL_STRING("copy show black? ", sendOne(h, port, fxSlot).c_str());
    }
}

void test_an_overlapped_frame_goes_to_show_task_and_is_awaited_before_the_next_copy() {
    for (uint8_t fx : {(uint8_t)FX_LAVA, (uint8_t)FX_AURORA, (uint8_t)FX_FIREFLIES}) {
        FrameHandOff h;
        RecordingPort port;
        // Nothing is in flight before the first frame, and nothing to keep a gap from.
        TEST_ASSERT_EQUAL_STRING("copy task ", sendOne(h, port, fx).c_str());
        for (int i = 0; i < 5; i++)
            TEST_ASSERT_EQUAL_STRING("await copy task+gap ", sendOne(h, port, fx).c_str());
    }
}

void test_a_serial_frame_after_an_overlapped_one_awaits_it_and_keeps_the_latch_gap() {
    FrameHandOff h;
    RecordingPort port;
    sendOne(h, port, FX_LAVA);
    // LEDTask may enter FastLED only once ShowTask's frame is out, and that
    // frame's show has only just ended: the strip needs its quiet line.
    TEST_ASSERT_EQUAL_STRING("await copy gap show black? ", sendOne(h, port, FX_FIRE).c_str());
    // From here on the fire is on its own: no wait, no gap, no ShowTask.
    TEST_ASSERT_EQUAL_STRING("copy show black? ", sendOne(h, port, FX_FIRE).c_str());
    TEST_ASSERT_EQUAL_STRING("copy show black? ", sendOne(h, port, FRAME_FX_NONE).c_str());
    // A frame after a serial one is not held, whichever task shows it.
    TEST_ASSERT_EQUAL_STRING("copy task ", sendOne(h, port, FX_AURORA).c_str());
    TEST_ASSERT_EQUAL_STRING("await copy task+gap ", sendOne(h, port, FX_AURORA).c_str());
    TEST_ASSERT_EQUAL_STRING("await copy gap show black? ", sendOne(h, port, FRAME_FX_NONE).c_str());
}

void test_restart_blank_is_acknowledged_after_black_frames_led_task_sent_to_the_end() {
    FrameHandOff h;
    RecordingPort port;
    port.black = true;
    // An overlapped frame is still in flight when send() returns, whatever it
    // holds: it is never asked about and never counted.
    TEST_ASSERT_EQUAL_STRING("copy task ", sendOne(h, port, FX_LAVA).c_str());
    TEST_ASSERT_EQUAL_STRING("await copy task+gap ", sendOne(h, port, FX_LAVA).c_str());
    // The first black frame is judged after its show, and is not yet an answer.
    TEST_ASSERT_EQUAL_STRING("await copy gap show black? ", sendOne(h, port, FRAME_FX_NONE).c_str());
    for (int sent = 2; sent < BLANK_ACK_FRAMES; sent++)
        TEST_ASSERT_EQUAL_STRING("copy show black? ", sendOne(h, port, FRAME_FX_NONE).c_str());
    TEST_ASSERT_EQUAL_INT(0, port.acks);
    TEST_ASSERT_EQUAL_STRING("copy show black? ack ", sendOne(h, port, FRAME_FX_NONE).c_str());
    // The strip stays blanked through a whole portal upload: the answer holds.
    for (int i = 0; i < 2000; i++)
        TEST_ASSERT_EQUAL_STRING("copy show black? ack ", sendOne(h, port, FRAME_FX_NONE).c_str());

    // A lit frame starts the count over...
    port.black = false;
    TEST_ASSERT_EQUAL_STRING("copy show black? ", sendOne(h, port, FX_FIRE).c_str());
    port.black = true;
    for (int sent = 1; sent < BLANK_ACK_FRAMES; sent++)
        TEST_ASSERT_EQUAL_STRING("copy show black? ", sendOne(h, port, FRAME_FX_NONE).c_str());
    // ...and so does an overlapped one, one frame short of the answer.
    TEST_ASSERT_EQUAL_STRING("copy task ", sendOne(h, port, FX_FIREFLIES).c_str());
    for (int sent = 1; sent < BLANK_ACK_FRAMES; sent++)
        TEST_ASSERT_EQUAL_STRING("await copy gap show black? ", sendOne(h, port, FRAME_FX_NONE).c_str());
    TEST_ASSERT_EQUAL_STRING("copy show black? ack ", sendOne(h, port, FRAME_FX_NONE).c_str());
}

// The two LED tasks and the strip on a virtual clock. It fails the test the
// moment a step breaks a rule, whatever the order of the frames.
struct StripModel {
    static constexpr uint32_t SHOW_US = 24600;
    uint32_t now = 0;
    bool     showTaskBusy = false;      // notified, not awaited yet
    uint32_t showTaskEnd = 0;           // when its FastLED.show() returns
    bool     lineUsed = false;
    uint32_t lineFreeAt = 0;            // end of the latest show
    bool     lastOverlapped = false;
    bool     sendingSerial = false;     // the frame in send() right now
    bool     shownHere = false;
    bool     black = false;
    int      blackSerialRun = 0;        // black frames LEDTask sent to the end, in a row
    int      showsByLedTask = 0, showsByShowTask = 0, acks = 0;

    void startShow(uint32_t start) {
        // After an overlapped frame nothing else guarantees the strip its pause.
        if (lineUsed && lastOverlapped) TEST_ASSERT_TRUE(start - lineFreeAt >= STRIP_LATCH_US);
        lineUsed   = true;
        lineFreeAt = start + SHOW_US;
    }
    void awaitShowTask() {
        TEST_ASSERT_TRUE(showTaskBusy);
        if (now < showTaskEnd) now = showTaskEnd;
        showTaskBusy = false;
    }
    void copyFrame() { TEST_ASSERT_FALSE(showTaskBusy); }   // ledsOut[] is the frame being sent
    void keepLatchGap() {
        TEST_ASSERT_FALSE(showTaskBusy);
        // Holding a frame that follows a serial one could cost the fire a tick.
        TEST_ASSERT_TRUE(lastOverlapped);
        if (now - lineFreeAt < STRIP_LATCH_US) now = lineFreeAt + STRIP_LATCH_US;
    }
    void showInShowTask(bool afterOverlap) {
        TEST_ASSERT_FALSE(sendingSerial);
        TEST_ASSERT_FALSE(showTaskBusy);
        TEST_ASSERT_EQUAL(lastOverlapped, afterOverlap);
        const uint32_t start = (afterOverlap && now - lineFreeAt < STRIP_LATCH_US) ? lineFreeAt + STRIP_LATCH_US : now;
        startShow(start);
        showTaskEnd    = start + SHOW_US;
        showTaskBusy   = true;
        lastOverlapped = true;
        blackSerialRun = 0;
        showsByShowTask++;
    }
    void showHere() {
        TEST_ASSERT_TRUE(sendingSerial);
        TEST_ASSERT_FALSE(showTaskBusy);   // two tasks inside FastLED
        startShow(now);
        now += SHOW_US;
        lastOverlapped = false;
        shownHere      = true;
        showsByLedTask++;
    }
    bool sentBlack() {
        TEST_ASSERT_TRUE(shownHere);       // judged only once the frame is out
        blackSerialRun = black ? blackSerialRun + 1 : 0;
        return black;
    }
    void acknowledgeBlank() {
        TEST_ASSERT_TRUE(blackSerialRun >= BLANK_ACK_FRAMES);
        acks++;
    }
};

void test_hand_off_keeps_one_task_in_fastled_and_the_latch_gap_in_any_order_of_frames() {
    const uint8_t slots[] = {FX_FIRE, FX_LAVA, FX_AURORA, FX_FIREFLIES, FX_FIRE_TONGUES, FRAME_FX_NONE};
    FrameHandOff h;
    StripModel   m;
    uint32_t     rnd = 12345;
    int          serial = 0, overlapped = 0, expectedAcks = 0;
    for (int i = 0; i < 20000; i++) {
        rnd = rnd * 1664525u + 1013904223u;
        // Runs of one mode with single odd frames in between, as on the lamp.
        const uint8_t fxSlot = slots[((rnd >> 24) % 7 < 5) ? (i / 37) % 6 : (rnd >> 16) % 6];
        m.black = (rnd >> 8) % 3 != 0;
        m.now += 200 + (rnd >> 20) % 9000;   // the render, shorter and longer than a show's tail
        m.sendingSerial = !frameOverlapsShow(fxSlot);
        m.shownHere     = false;
        const uint32_t before = m.now;
        const bool     wasBusy = m.showTaskBusy;
        const int      acksBefore = m.acks;
        h.send(m, fxSlot);
        if (m.sendingSerial) {
            serial++;
            TEST_ASSERT_TRUE(m.shownHere);
            TEST_ASSERT_FALSE(m.showTaskBusy);
            // Nothing in flight before it: the show starts where the render
            // ended. The copy is the only step in between, and the model's
            // costs nothing.
            if (!wasBusy) TEST_ASSERT_EQUAL_UINT32(before + StripModel::SHOW_US, m.now);
            if (m.blackSerialRun >= BLANK_ACK_FRAMES) expectedAcks++;
            TEST_ASSERT_EQUAL_INT(m.blackSerialRun >= BLANK_ACK_FRAMES, m.acks - acksBefore);
        } else {
            overlapped++;
            TEST_ASSERT_TRUE(m.showTaskBusy);
            TEST_ASSERT_EQUAL_INT(acksBefore, m.acks);
        }
        m.now += 1000 - m.now % 1000;        // vTaskDelay(1): on to the next tick
    }
    TEST_ASSERT_EQUAL_INT(serial, m.showsByLedTask);
    TEST_ASSERT_EQUAL_INT(overlapped, m.showsByShowTask);
    TEST_ASSERT_EQUAL_INT(expectedAcks, m.acks);
    TEST_ASSERT_TRUE(serial > 5000 && overlapped > 5000 && expectedAcks > 500);
}

void test_frame_stats_period_is_show_to_show_when_render_overlaps_it() {
    FrameStats s;
    uint32_t t = runOverlappedFrames(s, 7000, 1, FX_FIREFLIES, 6700, 24600, 300);
    TEST_ASSERT_EQUAL_UINT32(0, s.frameUs());   // one show has no period yet
    t = runOverlappedFrames(s, t, 60, FX_FIREFLIES, 6700, 24600, 300);
    TEST_ASSERT_EQUAL_UINT32(6700, s.renderUs());
    TEST_ASSERT_EQUAL_UINT32(6700, s.renderUsFx(FX_FIREFLIES));
    TEST_ASSERT_EQUAL_UINT32(24600, s.showUs());
    TEST_ASSERT_EQUAL_UINT32(24900, s.frameUs());   // not render + show: the render is inside the show
    TEST_ASSERT_EQUAL_UINT32(402, fpsTenths(s.frameUs()));

    // Back to the fire: the period is render + show + the rest of the loop again.
    runFrames(s, t, 400, FX_FIRE, 500, 24600, 900);
    TEST_ASSERT_EQUAL_UINT32(26000, s.frameUs());
    TEST_ASSERT_EQUAL_UINT32(6700, s.renderUsFx(FX_FIREFLIES));
}

void test_frame_stats_split_render_show_and_period() {
    FrameStats s;
    TEST_ASSERT_EQUAL_UINT32(0, s.renderUs());
    TEST_ASSERT_EQUAL_UINT32(0, s.frameUs());

    uint32_t t = runFrames(s, 5000, 1, FX_FIRE, 1500, 24000, 1100);
    TEST_ASSERT_EQUAL_UINT32(1500, s.renderUs());
    TEST_ASSERT_EQUAL_UINT32(24000, s.showUs());
    TEST_ASSERT_EQUAL_UINT32(0, s.frameUs());   // one frame has no period yet

    runFrames(s, t, 50, FX_FIRE, 1500, 24000, 1100);
    TEST_ASSERT_EQUAL_UINT32(1500, s.renderUs());
    TEST_ASSERT_EQUAL_UINT32(24000, s.showUs());
    TEST_ASSERT_EQUAL_UINT32(1500 + 24000 + 1100, s.frameUs());
    TEST_ASSERT_EQUAL_UINT32(376, fpsTenths(s.frameUs()));
}

// micros() wraps every 71.6 minutes and the lamp runs for weeks.
void test_frame_stats_are_unaffected_by_the_micros_wrap() {
    FrameStats s;
    const uint32_t t0 = UINT32_MAX - 10 * 26600 - 700;   // the wrap lands inside a render
    const uint32_t t  = runFrames(s, t0, 40, FX_LAVA, 1500, 24000, 1100);
    TEST_ASSERT_TRUE(t < t0);
    TEST_ASSERT_EQUAL_UINT32(1500, s.renderUs());
    TEST_ASSERT_EQUAL_UINT32(24000, s.showUs());
    TEST_ASSERT_EQUAL_UINT32(26600, s.frameUs());
    TEST_ASSERT_EQUAL_UINT32(1500, s.renderUsFx(FX_LAVA));
    TEST_ASSERT_EQUAL_UINT32(1500, s.renderPeakUs());
}

void test_frame_stats_keep_one_render_average_per_effect() {
    FrameStats s;
    uint32_t t = runFrames(s, 0, 100, FX_FIRE, 1000, 24000, 1100);
    t = runFrames(s, t, 100, FX_FIREFLIES, 6000, 24000, 1100);
    TEST_ASSERT_EQUAL_UINT32(1000, s.renderUsFx(FX_FIRE));        // not dragged up by the fireflies
    TEST_ASSERT_EQUAL_UINT32(6000, s.renderUsFx(FX_FIREFLIES));   // and seeded, not approached from 1000
    TEST_ASSERT_EQUAL_UINT32(0, s.renderUsFx(FX_LAVA));
    TEST_ASSERT_EQUAL_UINT32(0, s.renderUsFx(FX_AURORA));
    TEST_ASSERT_EQUAL_UINT32(0, s.renderUsFx(FX_FIRE_TONGUES));
    // The second fire has an average of its own, apart from the first one's.
    t = runFrames(s, t, 100, FX_FIRE_TONGUES, 1300, 24000, 1100);
    TEST_ASSERT_EQUAL_UINT32(1300, s.renderUsFx(FX_FIRE_TONGUES));

    // The OTA bar: counted in the overall average, in no effect's.
    runFrames(s, t, 400, FRAME_FX_NONE, 40, 24000, 1100);
    TEST_ASSERT_EQUAL_UINT32(40, s.renderUs());
    TEST_ASSERT_EQUAL_UINT32(1000, s.renderUsFx(FX_FIRE));
    TEST_ASSERT_EQUAL_UINT32(6000, s.renderUsFx(FX_FIREFLIES));
}

void test_frame_stats_peak_shows_at_once_and_expires_within_two_windows() {
    FrameStats s;
    uint32_t t = runFrames(s, 0, FRAME_PEAK_WINDOW + 37, FX_FIRE, 1000, 24000, 1100);
    TEST_ASSERT_EQUAL_UINT32(1000, s.renderPeakUs());

    t = runFrames(s, t, 1, FX_FIRE, 9000, 24000, 1100);
    TEST_ASSERT_EQUAL_UINT32(9000, s.renderPeakUs());
    TEST_ASSERT_TRUE(s.renderUs() < 1600);   // the average barely moves; that is what the peak is for

    t = runFrames(s, t, FRAME_PEAK_WINDOW, FX_FIRE, 1000, 24000, 1100);
    TEST_ASSERT_EQUAL_UINT32(9000, s.renderPeakUs());   // held for at least one full window

    runFrames(s, t, FRAME_PEAK_WINDOW, FX_FIRE, 1000, 24000, 1100);
    TEST_ASSERT_EQUAL_UINT32(1000, s.renderPeakUs());   // and gone after two
}

// /debug documents the peak as "the last 256–512 frames": a slow first frame of a
// bucket stays in it while it is one of the last 2 x FRAME_PEAK_WINDOW - 1 frames.
void test_frame_stats_peak_window_is_exactly_two_buckets() {
    FrameStats s;
    uint32_t t = runFrames(s, 0, FRAME_PEAK_WINDOW, FX_FIRE, 1000, 24000, 1100);
    t = runFrames(s, t, 1, FX_FIRE, 9000, 24000, 1100);
    t = runFrames(s, t, 2 * FRAME_PEAK_WINDOW - 2, FX_FIRE, 1000, 24000, 1100);
    TEST_ASSERT_EQUAL_UINT32(9000, s.renderPeakUs());
    runFrames(s, t, 1, FX_FIRE, 1000, 24000, 1100);
    TEST_ASSERT_EQUAL_UINT32(1000, s.renderPeakUs());
}

// =============================================================================
//  Shared effect helpers (effect_math.h)
// =============================================================================

static float maxBrightness(Rgb8 c) { return (float)(c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b)); }

// The renderers below are the functions the lamp runs (lava.cpp, aurora.cpp and
// fireflies.cpp only add the clock and the temporal blend), so the brightness
// and motion floors hold for what ships, not for a copy of it.
static Rgb8 g_frame[NUM_LEDS], g_frame2[NUM_LEDS];

static double frameMean(const Rgb8 *f) {
    double sum = 0.0;
    for (int i = 0; i < NUM_LEDS; i++) sum += maxBrightness(f[i]);
    return sum / NUM_LEDS;
}

static double frameChange(const Rgb8 *a, const Rgb8 *b) {
    double sum = 0.0;
    for (int i = 0; i < NUM_LEDS; i++) sum += fabsf(maxBrightness(a[i]) - maxBrightness(b[i]));
    return sum / NUM_LEDS;
}

static bool sameRgb(Rgb8 a, Rgb8 b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

static uint16_t g_testRand = 0;
static uint16_t testRand16() { g_testRand = (uint16_t)(g_testRand * 2053u + 13849u); return g_testRand; }

void test_tube_dx_wraps_the_short_way_round() {
    // Columns 0 and 19 are neighbours on the tube: one column apart, not 19.
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f * LAVA_ASPECT, tubeDx(0.0f, 19.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, tubeDx(3.0f, 7.0f), tubeDx(7.0f, 3.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, (COLUMNS / 2) * LAVA_ASPECT, tubeDx(0.0f, (float)(COLUMNS / 2)));
}

void test_pixel_index_puts_the_base_row_at_the_end_of_the_strip() {
    TEST_ASSERT_EQUAL_INT(NUM_LEDS - COLUMNS, pixelIndex(0, 0));
    TEST_ASSERT_EQUAL_INT(NUM_LEDS - 1, pixelIndex(COLUMNS - 1, 0));
    TEST_ASSERT_EQUAL_INT(0, pixelIndex(0, ROWS - 1));
}

void test_frame_dt_caps_a_pause_and_survives_the_millis_wrap() {
    uint32_t last = 1000;
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.025f, frameDt(1025, last, 0.1f));
    TEST_ASSERT_EQUAL_UINT32(1025, last);
    TEST_ASSERT_EQUAL_FLOAT(0.1f, frameDt(61025, last, 0.1f));          // a minute's pause is one capped step
    last = 0xFFFFFFF0u;
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.026f, frameDt(10, last, 0.1f));   // 16 ms before the wrap + 10 after
    TEST_ASSERT_EQUAL_FLOAT(0.0f, frameDt(10, last, 0.1f));
}

// The reference periods as the effects pass them.
static const float LAVA_REF = msToSeconds(LAVA_REF_MS), AURORA_REF = msToSeconds(AURORA_REF_MS),
                   FLY_REF = msToSeconds(FLY_REF_MS);

void test_blend_for_dt_is_the_tuned_amount_at_the_reference_period() {
    // The look was tuned at one frame per reference period: there every amount
    // must come back untouched, for the dt frameDt() really produces.
    const uint32_t refMs[] = {LAVA_REF_MS, AURORA_REF_MS, FLY_REF_MS};
    for (uint32_t ms : refMs) {
        uint32_t last = 5000;
        const float dt = frameDt(5000 + ms, last, 0.1f);
        for (int per = 0; per <= 255; per++)
            TEST_ASSERT_EQUAL_UINT8(per, blendForDt((uint8_t)per, dt, msToSeconds(ms)));
    }
    TEST_ASSERT_EQUAL_UINT8(LAVA_BLEND, blendForDt(LAVA_BLEND, LAVA_REF, LAVA_REF));
    TEST_ASSERT_EQUAL_UINT8(AURORA_BLEND, blendForDt(AURORA_BLEND, AURORA_REF, AURORA_REF));
    TEST_ASSERT_EQUAL_UINT8(FLY_BLEND, blendForDt(FLY_BLEND, FLY_REF, FLY_REF));
}

void test_blend_for_dt_is_never_more_than_the_tuned_amount() {
    // A late frame, and the first one after a pause (dt capped at *_DT_MAX),
    // blend as they always did: an effect switch stays a cross-fade.
    for (int per = 0; per <= 255; per++) {
        TEST_ASSERT_EQUAL_UINT8(per, blendForDt((uint8_t)per, 0.033f, LAVA_REF));
        TEST_ASSERT_EQUAL_UINT8(per, blendForDt((uint8_t)per, LAVA_DT_MAX, LAVA_REF));
        uint8_t prev = 0;
        for (uint32_t ms = 1; ms <= LAVA_REF_MS; ms++) {
            const uint8_t b = blendForDt((uint8_t)per, msToSeconds(ms), LAVA_REF);
            TEST_ASSERT_TRUE(b >= prev && b <= per);
            prev = b;
        }
        // dt == 0 is an effect's first frame, where frameDt() starts its clock.
        TEST_ASSERT_EQUAL_UINT8(per, blendForDt((uint8_t)per, 0.0f, LAVA_REF));
    }
    uint32_t last = 777;
    TEST_ASSERT_EQUAL_UINT8(FLY_BLEND, blendForDt(FLY_BLEND, frameDt(777, last, FLY_DT_MAX), FLY_REF));
    TEST_ASSERT_EQUAL_UINT8(255, blendForDt(255, 0.001f, LAVA_REF));      // "replace" stays "replace"
    TEST_ASSERT_EQUAL_UINT8(0, blendForDt(0, 0.020f, LAVA_REF));
}

void test_blend_for_dt_keeps_the_smoothing_time_at_a_higher_frame_rate() {
    // What is left of the old picture after one second must not depend on the
    // frame period. With the constant per-frame amount it did: at 24 ms the
    // lava kept 0.02 % where the tuned 31 ms kept 0.12 %.
    struct { uint8_t per; uint32_t refMs; } fx[] = {
        {LAVA_BLEND, LAVA_REF_MS}, {AURORA_BLEND, AURORA_REF_MS}, {FLY_BLEND, FLY_REF_MS}};
    for (const auto &e : fx) {
        const double tuned = pow(1.0 - e.per / 255.0, 1000.0 / e.refMs);
        for (uint32_t ms = 12; ms <= e.refMs; ms++) {
            const uint8_t b    = blendForDt(e.per, msToSeconds(ms), msToSeconds(e.refMs));
            const double  left = pow(1.0 - b / 255.0, 1000.0 / ms);
            // Within the 8-bit rounding of the amount: up to half a step, every frame.
            const double slack = (1000.0 / ms) * log((255.0 - b + 0.5) / (255.0 - b - 0.5)) / 2.0;
            TEST_ASSERT_TRUE(fabs(log(left / tuned)) <= 1.01 * slack);
        }
        const double constant = pow(1.0 - e.per / 255.0, 1000.0 / 24.0);
        TEST_ASSERT_TRUE(constant < 0.5 * tuned);   // the drift the helper removes
    }
    // The amounts at the ~24.5 ms the strip allows (dt alternates 24 and 25 ms).
    TEST_ASSERT_EQUAL_UINT8(38, blendForDt(LAVA_BLEND, 0.024f, LAVA_REF));
    TEST_ASSERT_EQUAL_UINT8(39, blendForDt(LAVA_BLEND, 0.025f, LAVA_REF));
    TEST_ASSERT_EQUAL_UINT8(34, blendForDt(AURORA_BLEND, 0.024f, AURORA_REF));
    TEST_ASSERT_EQUAL_UINT8(35, blendForDt(AURORA_BLEND, 0.025f, AURORA_REF));
    TEST_ASSERT_EQUAL_UINT8(76, blendForDt(FLY_BLEND, 0.024f, FLY_REF));
    TEST_ASSERT_EQUAL_UINT8(79, blendForDt(FLY_BLEND, 0.025f, FLY_REF));
}

void test_rand_range_spans_exactly_lo_to_hi() {
    TEST_ASSERT_EQUAL_FLOAT(-1.0f, randRange(-1.0f, 1.0f, 0));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, randRange(-1.0f, 1.0f, 65535));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 3.0f, randRange(2.0f, 4.0f, 32768));
}

void test_add_sat_clips_at_white() {
    Rgb8 px = {250, 10, 0};
    addSat(px, {10, 10, 0});
    TEST_ASSERT_TRUE(sameRgb(px, {255, 20, 0}));
}

// =============================================================================
//  Lava lamp (lava_math.h)
// =============================================================================

void test_lava_field_is_seamless_across_the_tube_join() {
    // A blob sitting on the join must look the same on both sides of it.
    const LavaBlob b[1] = {{19.5f, 20.0f, 3.0f}};
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, lavaField(b, 1, 0.0f, 20.0f, 0.0f), lavaField(b, 1, 19.0f, 20.0f, 0.0f));
}

void test_lava_blob_centre_is_wax_and_far_liquid_is_not() {
    const LavaBlob b[1] = {{10.0f, 20.0f, LAVA_R_MIN}};
    TEST_ASSERT_TRUE(lavaField(b, 1, 10.0f, 20.0f, 0.0f) > LAVA_EDGE_HI);
    // Opposite side of the tube, mid-height: only a trace of field left.
    TEST_ASSERT_TRUE(lavaField(b, 1, 0.0f, 35.0f, 0.0f) < LAVA_EDGE_LO);
}

void test_lava_two_nearby_blobs_merge() {
    // Each alone leaves the midpoint as liquid; together they bridge it.
    const float r = 2.6f;
    const LavaBlob a[1] = {{8.0f, 20.0f, r}}, both[2] = {{8.0f, 20.0f, r}, {12.0f, 20.0f, r}};
    TEST_ASSERT_TRUE(lavaField(a, 1, 10.0f, 20.0f, 0.0f) < LAVA_EDGE_HI);
    TEST_ASSERT_TRUE(lavaField(both, 2, 10.0f, 20.0f, 0.0f) >= LAVA_EDGE_HI);
}

void test_lava_pool_covers_the_base_and_fades_above_it() {
    for (float w = -0.7f; w <= 0.7f; w += 0.35f) {
        TEST_ASSERT_TRUE(lavaField(nullptr, 0, 5.0f, 0.0f, w) > LAVA_EDGE_HI);   // base row is wax
        TEST_ASSERT_TRUE(lavaField(nullptr, 0, 5.0f, 6.0f, w) < LAVA_EDGE_LO);   // clear liquid above
    }
}

void test_lava_wobble_stays_within_the_pool_bound() {
    // lavaField divides by (y + 1 + wobble); |wobble| <= 0.7 keeps it above 0.3.
    for (int x = 0; x < COLUMNS; x++)
        for (float t = 0.0f; t < 60.0f; t += 0.37f)
            TEST_ASSERT_TRUE(fabsf(lavaWobble((float)x, t)) <= 0.7f);
}

void test_lava_step_keeps_blobs_on_the_tube() {
    LavaMotion m = {19.9f, LAVA_DRIFT_MAX, 0.0f, LAVA_SPEED_MAX, LAVA_R_MAX, 0.0f};
    for (int i = 0; i < 4000; i++) {
        const LavaBlob b = lavaStep(m, 0.05f);
        TEST_ASSERT_TRUE(b.x >= 0.0f && b.x < (float)COLUMNS);
        TEST_ASSERT_TRUE(b.y >= -1e-3f && b.y <= (float)(ROWS - 1) + 1e-3f);
        TEST_ASSERT_TRUE(b.r <= LAVA_R_MAX * (1.0f + LAVA_BREATHE_DEPTH) + 1e-3f);
    }
}

void test_lava_wax_is_never_dark_in_any_theme() {
    // The tones come from heatRamp() off its 0x40 seams: a seam hit would give
    // black wax. Solid wax must be clearly brighter than the liquid behind it.
    for (uint8_t th = 0; th < THEME_COUNT; th++) {
        const LavaPal p = lavaPalette(th);
        for (float f = LAVA_EDGE_HI; f < 50.0f; f *= 1.5f) {
            const Rgb8 wax = lavaColor(p, f, 0.5f);
            TEST_ASSERT_TRUE(maxBrightness(wax) >= 64.0f);   // shaded rim of the deepest theme (Ember) is ~100
            TEST_ASSERT_TRUE(maxBrightness(wax) > 3.0f * maxBrightness(lavaColor(p, 0.0f, 0.5f)));
        }
    }
}

void test_lava_liquid_is_dim_and_lit_from_below() {
    for (uint8_t th = 0; th < THEME_COUNT; th++) {
        const LavaPal p = lavaPalette(th);
        const Rgb8 low = lavaColor(p, 0.0f, 0.0f), high = lavaColor(p, 0.0f, 1.0f);
        TEST_ASSERT_TRUE(maxBrightness(low) <= LAVA_BG_LEVEL);
        TEST_ASSERT_TRUE(maxBrightness(high) <= maxBrightness(low));
    }
}

void test_lava_colour_brightens_monotonically_into_a_blob() {
    // Edge, body and core tints each blend towards a brighter tone, so walking
    // from liquid into a blob centre never gets darker.
    for (uint8_t th = 0; th < THEME_COUNT; th++) {
        const LavaPal p = lavaPalette(th);
        float prev = -1.0f;
        for (float f = 0.0f; f < 10.0f; f += 0.05f) {
            const Rgb8 c = lavaColor(p, f, 0.3f);
            const float sum = (float)c.r + c.g + c.b;
            TEST_ASSERT_TRUE(sum + 1.5f >= prev);   // allow uint8 rounding
            prev = sum;
        }
    }
}

void test_lava_colour_shortcuts_change_no_value() {
    // lavaColor() takes the rim once per frame, the liquid once per row and skips
    // the wax where there is none. The straight five-mix form it replaced must
    // give the same bytes for every field, row and theme.
    for (uint8_t th = 0; th < THEME_COUNT; th++) {
        const LavaPal p = lavaPalette(th);
        for (int y = 0; y < ROWS; y++) {
            const float yNorm = (float)y / (float)(ROWS - 1);
            for (float f = 0.0f; f < 10.0f; f += 0.003f) {
                const Rgb8 liquid = mixRgb({0, 0, 0}, p.liquid, 1.0f - 0.5f * yNorm);
                const Rgb8 rim    = mixRgb({0, 0, 0}, p.wax, LAVA_RIM_SHADE);
                const Rgb8 body   = mixRgb(rim, p.wax, smoothStep(LAVA_EDGE_LO, LAVA_CORE_LO, f));
                const Rgb8 wax    = mixRgb(body, p.core, LAVA_CORE_MIX * smoothStep(LAVA_CORE_LO, LAVA_CORE_HI, f));
                TEST_ASSERT_TRUE(sameRgb(mixRgb(liquid, wax, smoothStep(LAVA_EDGE_LO, LAVA_EDGE_HI, f)), lavaColor(p, f, yNorm)));
            }
        }
    }
}

void test_lava_render_is_the_plain_colour_of_the_plain_field() {
    const LavaBlob b[2] = {{4.0f, 12.0f, 3.0f}, {19.6f, 30.0f, 2.5f}};
    const double times[] = {0.0, 7.3, 3e6};
    for (double t : times) {
        for (uint8_t th = 0; th < THEME_COUNT; th++) {
            const LavaPal p = lavaPalette(th);
            lavaRender(b, 2, t, th, g_frame);
            for (int y = 0; y < ROWS; y++)
                for (int x = 0; x < COLUMNS; x++) {
                    const float f = lavaField(b, 2, (float)x, (float)y, lavaWobble((float)x, t));
                    TEST_ASSERT_TRUE(sameRgb(lavaColor(p, f, (float)y / (float)(ROWS - 1)), g_frame[pixelIndex(x, y)]));
                }
        }
    }
    // A blob's centre is wax, clearly brighter than the liquid on the far side of the tube.
    TEST_ASSERT_TRUE(maxBrightness(g_frame[pixelIndex(4, 12)]) > 3.0f * maxBrightness(g_frame[pixelIndex(14, 20)]));
}

void test_lava_start_up_keeps_every_blob_inside_its_ranges() {
    LavaMotion m[LAVA_BLOBS];
    for (int seed = 0; seed < 200; seed++) {
        g_testRand = (uint16_t)(seed * 331);
        lavaInit(m, LAVA_BLOBS, testRand16);
        for (const LavaMotion &b : m) {
            TEST_ASSERT_TRUE(b.x >= 0.0f && b.x <= (float)COLUMNS);
            TEST_ASSERT_TRUE(fabsf(b.vx) <= LAVA_DRIFT_MAX);
            TEST_ASSERT_TRUE(b.speed >= LAVA_SPEED_MIN && b.speed <= LAVA_SPEED_MAX);
            TEST_ASSERT_TRUE(b.r >= LAVA_R_MIN && b.r <= LAVA_R_MAX);
        }
    }
}

// =============================================================================
//  Aurora (aurora_math.h)
// =============================================================================

void test_aurora_waves_are_seamless_across_the_tube_join() {
    // Column COLUMNS is column 0 again: every travelling wave must agree there.
    for (float t = 0.0f; t < 120.0f; t += 3.7f) {
        TEST_ASSERT_FLOAT_WITHIN(1e-3f, auroraCurtain(0.0f, t), auroraCurtain((float)COLUMNS, t));
        TEST_ASSERT_FLOAT_WITHIN(1e-3f, auroraHem(0.0f, t), auroraHem((float)COLUMNS, t));
    }
}

void test_aurora_curtain_has_open_sky_and_full_curtain() {
    // Over time some columns must be fully open and some fully lit, or the
    // display degenerates into a uniform glow.
    bool open = false, full = false;
    for (float t = 0.0f; t < 200.0f; t += 1.3f)
        for (int x = 0; x < COLUMNS; x++) {
            const float c = auroraCurtain((float)x, t);
            TEST_ASSERT_TRUE(c >= 0.0f && c <= 1.0f);
            open |= (c == 0.0f);
            full |= (c == 1.0f);
        }
    TEST_ASSERT_TRUE(open);
    TEST_ASSERT_TRUE(full);
}

void test_aurora_hem_stays_on_the_lamp() {
    for (float t = 0.0f; t < 200.0f; t += 0.9f)
        for (int x = 0; x < COLUMNS; x++) {
            const float h = auroraHem((float)x, t);
            TEST_ASSERT_TRUE(h >= 1.0f && h <= (float)ROWS - 10.0f);
        }
}

void test_aurora_light_peaks_at_the_hem_and_fades_both_ways() {
    const float hem = 12.0f;
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 1.0f, auroraVertical(hem, hem));
    TEST_ASSERT_TRUE(auroraVertical(hem - 5.0f, hem) < 0.05f);              // dies within a few rows below
    TEST_ASSERT_TRUE(auroraVertical(hem + 3.0f, hem) > 0.7f);               // long rays above
    TEST_ASSERT_TRUE(auroraVertical(hem + 20.0f, hem) < auroraVertical(hem + 10.0f, hem));
}

void test_aurora_ray_shimmer_stays_in_range() {
    for (int x = 0; x < COLUMNS; x++)
        for (float t = 0.0f; t < 50.0f; t += 0.31f) {
            const float r = auroraRay(x, t);
            TEST_ASSERT_TRUE(r >= 1.0f - AURORA_RAY_DEPTH - 1e-4f && r <= 1.0f + 1e-4f);
        }
}

void test_aurora_open_sky_is_only_the_dim_sky_colour() {
    for (uint8_t th = 0; th < THEME_COUNT; th++) {
        const AuroraPal p = auroraPalette(th);
        const Rgb8 c = auroraColor(p, 0.0f, 1.0f, 1.0f, 20.0f, 10.0f);
        TEST_ASSERT_EQUAL_UINT8(p.sky.r, c.r);
        TEST_ASSERT_EQUAL_UINT8(p.sky.g, c.g);
        TEST_ASSERT_EQUAL_UINT8(p.sky.b, c.b);
        TEST_ASSERT_TRUE(maxBrightness(p.sky) <= 20.0f);   // a dark night-blue, not a glow
    }
}

void test_aurora_curtain_is_bright_at_the_hem_in_every_theme() {
    for (uint8_t th = 0; th < THEME_COUNT; th++) {
        const Rgb8 c = auroraColor(auroraPalette(th), 1.0f, 1.0f, 1.0f, 12.0f, 12.0f);
        TEST_ASSERT_TRUE(maxBrightness(c) >= 150.0f);
    }
}

void test_aurora_is_not_too_dark_to_see() {
    // Regression: the first tuning averaged 19/255 per pixel, which read as the
    // brightness slider's minimum even at 100 %. Average the brightest channel
    // over the whole lamp for a minute of motion; the lava lamp sits near 80.
    for (uint8_t th = 0; th < THEME_COUNT; th++) {
        double sum = 0.0;
        int    n   = 0;
        for (double t = 0.0; t < 60.0; t += 0.5, n++) {
            auroraRender(nullptr, 0, t, th, g_frame);
            sum += frameMean(g_frame);
        }
        TEST_ASSERT_TRUE(sum / n >= 60.0);
    }
}

void test_aurora_visibly_moves() {
    // Regression: the first version changed each pixel by 6.9/255 per 0.5 s on
    // average and read as frozen light; the lava lamp manages ~15. Require at
    // least 12 so the curtains are seen to drift, fold and surge.
    double sum = 0.0;
    int    n   = 0;
    Rgb8  *prev = g_frame, *now = g_frame2;
    auroraRender(nullptr, 0, 0.0, 0, prev);
    for (double t = 0.5; t < 60.0; t += 0.5, n++) {
        auroraRender(nullptr, 0, t, 0, now);
        sum += frameChange(prev, now);
        Rgb8 *swap = prev; prev = now; now = swap;
    }
    TEST_ASSERT_TRUE(sum / n >= 12.0);
}

void test_aurora_render_is_the_plain_forms_plus_the_stars() {
    const AuroraStar stars[2] = {{3, 30, 1.0f, 0.5f}, {17, 8, 0.7f, 2.0f}};
    const double times[] = {0.0, 4.4, 9.1, 3e6};
    for (double t : times) {
        for (uint8_t th = 0; th < THEME_COUNT; th++) {
            const AuroraPal p     = auroraPalette(th);
            const float     pulse = 1.0f - AURORA_PULSE_DEPTH * (0.5f + 0.5f * sinf(wrapPhase(0.3 * t)));
            auroraRender(nullptr, 0, t, th, g_frame);
            for (int y = 0; y < ROWS; y++)
                for (int x = 0; x < COLUMNS; x++) {
                    const Rgb8 c = auroraColor(p, auroraCurtain((float)x, t), auroraRay(x, t) * auroraSurge((float)x, t),
                                               pulse, (float)y, auroraHem((float)x, t));
                    TEST_ASSERT_TRUE(sameRgb(c, g_frame[pixelIndex(x, y)]));
                }
            // Each star adds its twinkle to its own pixel and touches nothing else.
            auroraRender(stars, 2, t, th, g_frame2);
            for (int i = 0; i < NUM_LEDS; i++) {
                Rgb8 want = g_frame[i];
                for (const AuroraStar &s : stars) {
                    if (i != pixelIndex(s.x, s.y)) continue;
                    const float   tw = 0.5f + 0.5f * sinf(wrapPhase((double)s.rate * t) + s.phase);
                    const uint8_t v  = (uint8_t)(AURORA_STAR_LEVEL * tw * tw);
                    addSat(want, {v, v, v});
                }
                TEST_ASSERT_TRUE(sameRgb(want, g_frame2[i]));
            }
        }
    }
}

void test_aurora_surge_sweeps_and_fades() {
    // Outside a surge's band the light is untouched; inside it is boosted, and
    // between surges (phase 0) there is no boost anywhere.
    for (int x = 0; x < COLUMNS; x++) {
        const float s = auroraSurge((float)x, 0.0f);
        TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, s);
    }
    float peak = 0.0f;
    for (int x = 0; x < COLUMNS; x++) {
        const float s = auroraSurge((float)x, AURORA_SURGE_PERIOD * 0.5f);
        TEST_ASSERT_TRUE(s >= 1.0f && s <= 1.0f + AURORA_SURGE_GAIN + 1e-4f);
        if (s > peak) peak = s;
    }
    TEST_ASSERT_TRUE(peak > 1.0f + 0.8f * AURORA_SURGE_GAIN);
}

void test_aurora_surge_band_travels_and_alternates_direction() {
    // First surge starts at column 0 and runs upward through the columns; the
    // second starts elsewhere and runs back. Both fade in from nothing to the full gain.
    TEST_ASSERT_TRUE(auroraSurgeBand(1.0).pos < auroraSurgeBand(2.0).pos);
    const double second = AURORA_SURGE_PERIOD;
    TEST_ASSERT_TRUE(auroraSurgeBand(second + 0.5).pos > auroraSurgeBand(second + 1.0).pos);
    TEST_ASSERT_TRUE(fabsf(auroraSurgeBand(second).pos - auroraSurgeBand(0.0).pos) > 1.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, auroraSurgeBand(second).gain);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, AURORA_SURGE_GAIN, auroraSurgeBand(second * 1.5).gain);
}

void test_aurora_colour_shifts_from_body_to_top_with_height() {
    // Default theme: green body low, violet top high — blue/green ratio rises.
    const AuroraPal p = auroraPalette(0);
    const Rgb8 low  = auroraColor(p, 1.0f, 1.0f, 1.0f, 14.0f, 10.0f);
    const Rgb8 high = auroraColor(p, 1.0f, 1.0f, 1.0f, 32.0f, 10.0f);
    TEST_ASSERT_TRUE(low.g > low.b);
    TEST_ASSERT_TRUE((float)high.b / (high.g + 1.0f) > (float)low.b / (low.g + 1.0f));
}

// =============================================================================
//  Fireflies (firefly_math.h)
// =============================================================================

static void flySwarm(Firefly *fl) {
    // Deterministic spread over the documented ranges.
    for (int i = 0; i < FLY_COUNT; i++) {
        const float u = (float)((i * 37) % FLY_COUNT) / FLY_COUNT, v = (float)((i * 17) % FLY_COUNT) / FLY_COUNT;
        fl[i] = {u * COLUMNS, FLY_Y_MIN + v * (FLY_Y_MAX - FLY_Y_MIN), 6.283f * v,
                 FLY_SPEED_MIN + u * (FLY_SPEED_MAX - FLY_SPEED_MIN), 0.0f,
                 FLY_PERIOD_MIN + v * (FLY_PERIOD_MAX - FLY_PERIOD_MIN), FLY_FLASH_MIN + u * (FLY_FLASH_MAX - FLY_FLASH_MIN)};
        fl[i].flash = flyFlashFor(fl[i].period, fl[i].flash);   // as flyInit() does
        fl[i].phase = u * fl[i].period;
    }
}

void test_fly_glow_rises_peaks_fades_and_keeps_an_ember() {
    const float flash = 1.6f;
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, FLY_EMBER, flyGlow(0.0f, flash));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, flyGlow(FLY_RISE * flash, flash));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, FLY_EMBER, flyGlow(flash, flash));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, FLY_EMBER, flyGlow(flash + 2.0f, flash));
    float prev = 0.0f;
    for (float t = 0.0f; t <= FLY_RISE * flash; t += 0.01f) { const float g = flyGlow(t, flash); TEST_ASSERT_TRUE(g + 1e-5f >= prev); prev = g; }
    for (float t = FLY_RISE * flash; t <= flash; t += 0.01f) { const float g = flyGlow(t, flash); TEST_ASSERT_TRUE(g <= prev + 1e-5f); prev = g; }
}

void test_fly_step_wraps_round_the_tube_and_bounces_off_top_and_bottom() {
    Firefly f = {19.9f, FLY_Y_MAX - 0.1f, 0.3f, FLY_SPEED_MAX, 0.0f, 3.0f, 1.5f};
    for (int i = 0; i < 5000; i++) {
        flyStep(f, 0.05f, ((i * 7919) % 200) / 100.0f - 1.0f);
        TEST_ASSERT_TRUE(f.x >= 0.0f && f.x < (float)COLUMNS);
        TEST_ASSERT_TRUE(f.y >= FLY_Y_MIN && f.y <= FLY_Y_MAX);
        TEST_ASSERT_TRUE(f.phase >= 0.0f && f.phase < f.period);
    }
}

void test_fly_wander_step_is_unchanged_at_the_reference_period() {
    // Bit for bit, not "close": at the tuned frame period the flies must fly
    // exactly as they did when the step was FLY_TURN * turn * dt.
    uint32_t last = 0;
    const float dt = frameDt(FLY_REF_MS, last, FLY_DT_MAX);
    TEST_ASSERT_TRUE(flyWanderDt(dt) == dt);
    for (int i = 0; i <= 200; i++) {
        const float turn = (float)i / 100.0f - 1.0f;
        Firefly f = {7.3f, 20.0f, 0.1f * (float)i, 1.1f, 0.4f, 3.0f, 1.5f};
        float heading = f.heading;
        heading += FLY_TURN * turn * dt;
        flyStep(f, dt, turn);
        TEST_ASSERT_TRUE(f.heading == heading);
        TEST_ASSERT_TRUE(f.x == fmodf(7.3f + cosf(heading) * 1.1f * dt / LAVA_ASPECT + (float)COLUMNS, (float)COLUMNS));
    }
}

void test_fly_wander_step_is_the_geometric_mean_of_dt_and_the_reference_period() {
    // Exact, where the statistics below can only bound the step to a few
    // percent: sqrt(dt * ref), and flyStep() turns the heading by just that.
    const float ref = msToSeconds(FLY_REF_MS);
    for (uint32_t ms = 1; ms <= 100; ms++) {
        const float  dt = msToSeconds(ms);
        const double w  = flyWanderDt(dt);
        TEST_ASSERT_TRUE(fabs(w * w - (double)dt * ref) <= 1e-6 * dt * ref);
        for (float turn : {-1.0f, -0.37f, 0.0f, 0.5f, 1.0f}) {
            Firefly f = {7.3f, 20.0f, 0.9f, 0.0f, 0.4f, 3.0f, 1.5f};
            flyStep(f, dt, turn);
            TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.9f + FLY_TURN * turn * sqrtf(dt * ref), f.heading);
        }
    }
    // Not the old per-frame step anywhere but at the reference period.
    Firefly f = {7.3f, 20.0f, 0.9f, 0.0f, 0.4f, 3.0f, 1.5f};
    flyStep(f, 0.024f, 1.0f);
    TEST_ASSERT_TRUE(f.heading - 0.9f > 1.1f * FLY_TURN * 0.024f);
}

// testRand16() repeats after 65,536 numbers, fewer than one run below draws.
static uint32_t g_wanderRand = 0;
static uint16_t wanderRand16() {
    g_wanderRand = g_wanderRand * 1664525u + 1013904223u;
    return (uint16_t)(g_wanderRand >> 16);
}

// Spread (standard deviation, radians) of the heading over about one second of
// frames dt apart, per root second, over many flies. turnBy() is one frame's
// turn; the flies stand still (speed 0), so none bounces and flips its heading.
static double headingSpreadPerRootSecond(float dt, void (*turnBy)(Firefly &, float, float)) {
    const int flies = 20000, frames = (int)lroundf(1.0f / dt);
    g_wanderRand = 4242;
    double sum = 0.0, sumSq = 0.0;
    for (int i = 0; i < flies; i++) {
        Firefly f = {7.3f, 20.0f, 0.0f, 0.0f, 0.4f, 3.0f, 1.5f};
        for (int k = 0; k < frames; k++) turnBy(f, dt, randRange(-1.0f, 1.0f, wanderRand16()));
        sum += f.heading; sumSq += (double)f.heading * f.heading;
    }
    const double mean = sum / flies;
    return sqrt((sumSq / flies - mean * mean) / ((double)frames * dt));
}

void test_fly_wander_per_second_does_not_depend_on_the_frame_rate() {
    const float ref = msToSeconds(FLY_REF_MS);
    const double tuned = headingSpreadPerRootSecond(ref, flyStep);
    // Uniform steps in [-1, 1] have variance 1/3: FLY_TURN * sqrt(ref / 3).
    // 20,000 flies put the sampling error near 0.5 %.
    TEST_ASSERT_TRUE(fabs(tuned - FLY_TURN * sqrt(ref / 3.0)) <= 0.03 * tuned);
    for (float dt : {0.0125f, 0.020f, 0.024f, 0.025f, 0.040f})
        TEST_ASSERT_TRUE(fabs(headingSpreadPerRootSecond(dt, flyStep) - tuned) <= 0.03 * tuned);
    // The old step, for contrast: at 80 FPS the flies wandered 37 % less.
    const double old80 = headingSpreadPerRootSecond(
        0.0125f, [](Firefly &f, float dt, float turn) { f.heading += FLY_TURN * turn * dt; });
    TEST_ASSERT_TRUE(old80 < 0.7 * tuned);
}

void test_fly_halo_is_half_at_its_radius_and_negligible_at_reach() {
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f, flyHalo(0.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, flyHalo(FLY_HALO));
    // Pixels beyond FLY_REACH are skipped; what they lose must be invisible (< 2/255 at full flash).
    TEST_ASSERT_TRUE(255.0f * flyHalo((float)FLY_REACH + 1.0f) < 2.0f * 4.0f);
}

void test_fly_light_is_dark_when_off_and_whitens_at_full_flash() {
    for (uint8_t th = 0; th < THEME_COUNT; th++) {
        const FlyPal p = flyPalette(th);
        const Rgb8 off = flyLight(p, 0.0f), full = flyLight(p, 1.0f);
        TEST_ASSERT_EQUAL_UINT8(0, (uint8_t)maxBrightness(off));
        TEST_ASSERT_TRUE(maxBrightness(full) >= 200.0f);
        TEST_ASSERT_TRUE((int)full.r + full.g + full.b > (int)p.glow.r + p.glow.g + p.glow.b);   // core is whiter
    }
}

void test_fireflies_are_not_too_dark_to_see() {
    // Same regression guard as the aurora: the first tuning averaged 15/255.
    for (uint8_t th = 0; th < THEME_COUNT; th++) {
        Firefly fl[FLY_COUNT];
        flySwarm(fl);
        double sum = 0.0;
        for (int step = 0; step < 240; step++) {
            for (int i = 0; i < FLY_COUNT; i++) flyStep(fl[i], 0.25f, ((step * 31 + i * 17) % 200) / 100.0f - 1.0f);
            flyRender(fl, FLY_COUNT, th, g_frame);
            sum += frameMean(g_frame);
        }
        TEST_ASSERT_TRUE(sum / 240 >= 40.0);
    }
}

void test_fireflies_visibly_move_and_flash() {
    Firefly fl[FLY_COUNT];
    flySwarm(fl);
    Rgb8 *prev = g_frame, *now = g_frame2;
    flyRender(fl, FLY_COUNT, 0, prev);
    double sum = 0.0;
    for (int step = 0; step < 120; step++) {
        for (int i = 0; i < FLY_COUNT; i++) flyStep(fl[i], 0.5f, ((step * 13 + i * 29) % 200) / 100.0f - 1.0f);
        flyRender(fl, FLY_COUNT, 0, now);
        sum += frameChange(prev, now);
        Rgb8 *swap = prev; prev = now; now = swap;
    }
    TEST_ASSERT_TRUE(sum / 120 >= 12.0);
}

void test_fly_render_lights_only_the_window_round_a_fly() {
    // No flies: the night meadow alone. One fly at full flash on the tube join:
    // brightest at its own pixel, lit on both sides of the join, and nothing
    // beyond FLY_REACH is touched.
    for (uint8_t th = 0; th < THEME_COUNT; th++) {
        const FlyPal p = flyPalette(th);
        flyRender(nullptr, 0, th, g_frame);
        for (int y = 0; y < ROWS; y++)
            for (int x = 0; x < COLUMNS; x++)
                TEST_ASSERT_TRUE(sameRgb(flyNight(p, (float)y / (float)(ROWS - 1)), g_frame[pixelIndex(x, y)]));

        const float   flash = 1.6f;
        const Firefly f[1]  = {{0.0f, 20.0f, 0.0f, 1.0f, FLY_RISE * flash, 3.0f, flash}};
        flyRender(f, 1, th, g_frame2);
        TEST_ASSERT_TRUE(maxBrightness(g_frame2[pixelIndex(0, 20)]) >= 250.0f);
        TEST_ASSERT_TRUE(maxBrightness(g_frame2[pixelIndex(1, 20)]) > maxBrightness(g_frame[pixelIndex(1, 20)]));
        TEST_ASSERT_TRUE(sameRgb(g_frame2[pixelIndex(1, 20)], g_frame2[pixelIndex(COLUMNS - 1, 20)]));
        for (int y = 0; y < ROWS; y++)
            for (int x = FLY_REACH + 1; x < COLUMNS - FLY_REACH; x++)
                TEST_ASSERT_TRUE(sameRgb(g_frame[pixelIndex(x, y)], g_frame2[pixelIndex(x, y)]));
        for (int x = 0; x < COLUMNS; x++) {
            TEST_ASSERT_TRUE(sameRgb(g_frame[pixelIndex(x, 20 - FLY_REACH - 1)], g_frame2[pixelIndex(x, 20 - FLY_REACH - 1)]));
            TEST_ASSERT_TRUE(sameRgb(g_frame[pixelIndex(x, 20 + FLY_REACH + 1)], g_frame2[pixelIndex(x, 20 + FLY_REACH + 1)]));
        }
    }
}

void test_fly_start_up_keeps_every_fly_inside_its_ranges() {
    Firefly fl[FLY_COUNT];
    for (int seed = 0; seed < 50; seed++) {
        g_testRand = (uint16_t)(seed * 977);
        flyInit(fl, FLY_COUNT, testRand16);
        for (const Firefly &f : fl) {
            TEST_ASSERT_TRUE(f.x >= 0.0f && f.x <= (float)COLUMNS);
            TEST_ASSERT_TRUE(f.y >= FLY_Y_MIN && f.y <= FLY_Y_MAX);
            TEST_ASSERT_TRUE(f.speed >= FLY_SPEED_MIN && f.speed <= FLY_SPEED_MAX);
            TEST_ASSERT_TRUE(f.period >= FLY_PERIOD_MIN && f.period <= FLY_PERIOD_MAX);
            TEST_ASSERT_TRUE(f.flash <= f.period * FLY_FLASH_MAX_SHARE + 1e-5f);
            TEST_ASSERT_TRUE(f.phase >= 0.0f && f.phase <= f.period);
        }
    }
}

// =============================================================================
//  Long-uptime clocks, boot brightness, firefly flash cap
// =============================================================================

void test_effect_clocks_stay_smooth_after_months_of_uptime() {
    // Regression: effect time was a float. It stops advancing at 2^19 s (~5 days of
    // 25 ms frames) and sinf() of a large float argument is noise long before that.
    // Neighbouring frames must differ by no more than the real slope allows.
    const double times[] = {3e6, 1e7, 1e9, 1e10};
    for (double t : times) {
        for (int x = 0; x < COLUMNS; x++) {
            TEST_ASSERT_TRUE(fabsf(auroraCurtain((float)x, t + 0.025) - auroraCurtain((float)x, t)) < 0.05f);
            TEST_ASSERT_TRUE(fabsf(auroraHem((float)x, t + 0.025) - auroraHem((float)x, t)) < 0.12f);
            TEST_ASSERT_TRUE(fabsf(auroraRay(x, t + 0.025) - auroraRay(x, t)) < 0.03f);
            TEST_ASSERT_TRUE(fabsf(auroraSurge((float)x, t + 0.025) - auroraSurge((float)x, t)) < 0.05f);
            TEST_ASSERT_TRUE(fabsf(lavaWobble((float)x, t + 0.025) - lavaWobble((float)x, t)) < 0.01f);
        }
    }
}

void test_per_frame_phase_helpers_equal_the_plain_forms() {
    // The renderers take the time-only phases once per frame; that must not change a pixel.
    const double times[] = {0.0, 12.34, 3e6, 1e9};
    for (double t : times) {
        const AuroraPhases ap = auroraPhases(t);
        const AuroraSurgeBand sb = auroraSurgeBand(t);
        const LavaWobblePhases lp = lavaWobblePhases(t);
        for (int x = 0; x < COLUMNS; x++) {
            TEST_ASSERT_EQUAL_FLOAT(auroraCurtain((float)x, t), auroraCurtainAt((float)x, ap));
            TEST_ASSERT_EQUAL_FLOAT(auroraHem((float)x, t), auroraHemAt((float)x, ap));
            TEST_ASSERT_EQUAL_FLOAT(auroraSurge((float)x, t), auroraSurgeAt((float)x, sb));
            TEST_ASSERT_EQUAL_FLOAT(lavaWobble((float)x, t), lavaWobbleAt((float)x, lp));
        }
    }
}

void test_wrap_phase_stays_within_two_pi() {
    const double args[] = {0.0, 1.0, -1.0, 6.3, 1e6, -1e6, 1e12};
    for (double a : args) {
        const float w = wrapPhase(a);
        TEST_ASSERT_TRUE(w > -6.2832f && w < 6.2832f);
        TEST_ASSERT_FLOAT_WITHIN(1e-3f, sinf((float)fmod(a, 2.0 * M_PI)), sinf(w));
    }
}

void test_lava_blob_phases_stay_wrapped_and_motion_stays_continuous() {
    LavaMotion m = {5.0f, 0.2f, 0.0f, LAVA_SPEED_MAX, LAVA_R_MAX, 0.0f};
    const float twoPi = 2.0f * (float)M_PI;
    float prevY = lavaStep(m, 0.025f).y;
    for (long i = 0; i < 2000000; i++) {     // ~14 hours of 40 FPS frames: many wraps
        const LavaBlob b = lavaStep(m, 0.025f);
        TEST_ASSERT_TRUE(m.phase >= 0.0f && m.phase < twoPi + 1e-3f);
        TEST_ASSERT_TRUE(m.breathe >= 0.0f && m.breathe < twoPi + 1e-3f);
        TEST_ASSERT_TRUE(fabsf(b.y - prevY) < 0.2f);   // max slope 19.5 * 0.3 rad/s * 0.025 s = 0.15 rows
        prevY = b.y;
    }
}

void test_boot_brightness_scale_matches_applied_raw_for_every_saved_brightness() {
    // main.cpp starts appliedRaw at BRIGHT_RAW_BOOT and setup() sets FastLED to the
    // same value; every frame is then shown at appliedRaw. So: saved 0 must map to
    // the boot value, and any other brightness must differ from it. A lamp saved
    // at 0 once booted at FastLED's default scale of 255.
    TEST_ASSERT_EQUAL_UINT8(BRIGHT_RAW_BOOT, brightToRaw(0));
    for (int b = BRIGHT_MIN + 1; b <= BRIGHT_MAX; b++)
        TEST_ASSERT_TRUE(brightToRaw((uint8_t)b) != BRIGHT_RAW_BOOT);
}

void test_fly_flash_is_always_shorter_than_its_cycle() {
    for (float period = FLY_PERIOD_MIN; period <= FLY_PERIOD_MAX; period += 0.05f)
        for (float flash = FLY_FLASH_MIN; flash <= FLY_FLASH_MAX; flash += 0.05f) {
            const float r = flyFlashFor(period, flash);
            TEST_ASSERT_TRUE(r <= period * FLY_FLASH_MAX_SHARE + 1e-5f);
            TEST_ASSERT_TRUE(r <= flash + 1e-6f);
            if (flash <= period * FLY_FLASH_MAX_SHARE) TEST_ASSERT_FLOAT_WITHIN(1e-6f, flash, r);   // untouched when already short
            // the ember pause exists: the glow has settled by the end of the flash
            TEST_ASSERT_FLOAT_WITHIN(0.05f, FLY_EMBER, flyGlow(r, r));
        }
}

// =============================================================================
//  isLampHost — the Host allow-list behind isWebRequest() and the /flash upload
// =============================================================================

static bool lampHost(const char *host) { return isLampHost(host, "firelamp", "192.168.1.57", ""); }

void test_lamp_host_accepts_the_lamps_own_names_and_address() {
    TEST_ASSERT_TRUE(lampHost("firelamp.local"));
    TEST_ASSERT_TRUE(lampHost("firelamp"));
    TEST_ASSERT_TRUE(lampHost("192.168.1.57"));
}

void test_lamp_host_accepts_port_80_and_no_other_port() {
    TEST_ASSERT_TRUE(lampHost("firelamp.local:80"));
    TEST_ASSERT_TRUE(lampHost("firelamp:80"));
    TEST_ASSERT_TRUE(lampHost("192.168.1.57:80"));
    TEST_ASSERT_FALSE(lampHost("firelamp.local:8080"));
    TEST_ASSERT_FALSE(lampHost("firelamp.local:8"));
    TEST_ASSERT_FALSE(lampHost("firelamp.local:"));
    TEST_ASSERT_FALSE(lampHost("192.168.1.57:443"));
    TEST_ASSERT_FALSE(lampHost("firelamp.local:80:80"));
    TEST_ASSERT_FALSE(lampHost(":80"));
}

void test_lamp_host_ignores_case() {
    TEST_ASSERT_TRUE(lampHost("FireLamp.Local"));
    TEST_ASSERT_TRUE(lampHost("FIRELAMP"));
    TEST_ASSERT_TRUE(isLampHost("firelamp.local", "FireLamp", "", ""));
    // mDNS renames the lamp after a name clash.
    TEST_ASSERT_TRUE(lampHost("firelamp-2.local"));
    TEST_ASSERT_TRUE(lampHost("FireLamp-12.local.:80"));
    TEST_ASSERT_TRUE(lampHost("firelamp-3"));
    TEST_ASSERT_FALSE(lampHost("firelamp-.local"));
    TEST_ASSERT_FALSE(lampHost("firelamp-2a.local"));
    TEST_ASSERT_FALSE(lampHost("firelamp-1234.local"));
    TEST_ASSERT_FALSE(lampHost("firelamp-2.local.evil.com"));
    TEST_ASSERT_FALSE(lampHost("firelamp-2.evil"));
    TEST_ASSERT_FALSE(lampHost("xfirelamp-2.local"));
}

void test_lamp_host_accepts_one_trailing_dot() {
    TEST_ASSERT_TRUE(lampHost("firelamp.local."));
    TEST_ASSERT_TRUE(lampHost("firelamp.local.:80"));
    TEST_ASSERT_TRUE(lampHost("firelamp."));
    TEST_ASSERT_FALSE(lampHost("firelamp.local.."));
    TEST_ASSERT_FALSE(lampHost("."));
}

// The attack: any name the attacker controls, pointed at the lamp's address.
void test_lamp_host_refuses_lookalike_names() {
    TEST_ASSERT_FALSE(lampHost("firelamp.local.evil.com"));
    TEST_ASSERT_FALSE(lampHost("firelamp.evil.com"));
    TEST_ASSERT_FALSE(lampHost("firelamp.xyz"));
    TEST_ASSERT_FALSE(lampHost("evil-firelamp.local"));
    TEST_ASSERT_FALSE(lampHost("xfirelamp"));
    TEST_ASSERT_FALSE(lampHost("firelamp.localx"));
    TEST_ASSERT_FALSE(lampHost("firelamp.loca"));
    TEST_ASSERT_FALSE(lampHost("firelam"));
    TEST_ASSERT_FALSE(lampHost("192.168.1.57.evil.com"));
    TEST_ASSERT_FALSE(lampHost("192.168.1.57.local"));
    TEST_ASSERT_FALSE(lampHost("evil.com"));
    TEST_ASSERT_FALSE(lampHost("firelamp.local@evil.com"));
    TEST_ASSERT_FALSE(lampHost(" firelamp.local"));
    TEST_ASSERT_FALSE(lampHost("firelamp.local "));
}

void test_lamp_host_accepts_only_the_lamps_current_address() {
    TEST_ASSERT_FALSE(lampHost("192.168.1.5"));
    TEST_ASSERT_FALSE(lampHost("192.168.1.570"));
    TEST_ASSERT_FALSE(lampHost("192.168.1.58"));
    TEST_ASSERT_FALSE(lampHost("192.168.4.1"));
    TEST_ASSERT_FALSE(lampHost("192.168.001.057"));
    TEST_ASSERT_FALSE(lampHost("[::1]"));
    TEST_ASSERT_FALSE(lampHost("[fe80::1]:80"));
    TEST_ASSERT_TRUE(isLampHost("192.168.4.1", "firelamp", "192.168.1.57", "192.168.4.1"));
    TEST_ASSERT_TRUE(isLampHost("192.168.4.1:80", "firelamp", "0.0.0.0", "192.168.4.1"));
}

void test_lamp_host_refuses_an_empty_or_missing_host() {
    TEST_ASSERT_FALSE(lampHost(""));
    TEST_ASSERT_FALSE(lampHost(nullptr));
    // An interface that is down reports "" or 0.0.0.0: neither may make an empty
    // or all-zero Host pass.
    TEST_ASSERT_FALSE(isLampHost("", "firelamp", "", ""));
    TEST_ASSERT_FALSE(isLampHost("", "", "", ""));
    TEST_ASSERT_FALSE(isLampHost(".local", "", "", ""));
    TEST_ASSERT_FALSE(isLampHost("0.0.0.0", "firelamp", "0.0.0.0", "0.0.0.0"));
    TEST_ASSERT_FALSE(isLampHost("0.0.0.0", "firelamp", "", ""));
    TEST_ASSERT_TRUE(isLampHost("firelamp.local", "firelamp", nullptr, nullptr));
    TEST_ASSERT_TRUE(isLampHost("0.0.0.05", "firelamp", "0.0.0.05", ""));
}

// =============================================================================
//  mqttPasswordAction — what POST /setmqtt does with the saved password
// =============================================================================

void test_mqtt_password_is_kept_only_while_the_broker_stays() {
    TEST_ASSERT_TRUE(mqttPasswordAction("", false) == MqttPwAction::Keep);
    // The leak this closes: an empty field plus a new address made the lamp send
    // the saved password to that address.
    TEST_ASSERT_TRUE(mqttPasswordAction("", true) == MqttPwAction::Clear);
}

void test_mqtt_password_typed_is_stored_and_dash_clears() {
    TEST_ASSERT_TRUE(mqttPasswordAction("secret", false) == MqttPwAction::Store);
    TEST_ASSERT_TRUE(mqttPasswordAction("secret", true) == MqttPwAction::Store);
    TEST_ASSERT_TRUE(mqttPasswordAction("-", false) == MqttPwAction::Clear);
    TEST_ASSERT_TRUE(mqttPasswordAction("-", true) == MqttPwAction::Clear);
    TEST_ASSERT_TRUE(mqttPasswordAction("--", false) == MqttPwAction::Store);
    TEST_ASSERT_TRUE(mqttPasswordAction("-x", true) == MqttPwAction::Store);
    TEST_ASSERT_TRUE(mqttPasswordAction(" ", false) == MqttPwAction::Store);
}

// =============================================================================
//  mqttDiscoveryPayload — the Home Assistant discovery config
// =============================================================================

static const char DISCOVERY_TOPIC[] = "homeassistant/light/firelamp_aabbcc/config";

void test_mqtt_discovery_is_valid_json_with_the_light_and_its_topics() {
    char buf[MQTT_DISCOVERY_BYTES];
    const int n = mqttDiscoveryPayload(buf, sizeof(buf), "firelamp_aabbcc", "den/lamp", "abc1234");
    TEST_ASSERT_GREATER_THAN(0, n);
    TEST_ASSERT_EQUAL((int)strlen(buf), n);
    JsonDocument doc;
    TEST_ASSERT_TRUE(deserializeJson(doc, buf) == DeserializationError::Ok);
    TEST_ASSERT_TRUE(doc["name"].isNull());
    TEST_ASSERT_EQUAL_STRING("firelamp_aabbcc", doc["uniq_id"]);
    TEST_ASSERT_EQUAL_STRING("den/lamp/state", doc["stat_t"]);
    TEST_ASSERT_EQUAL_STRING("den/lamp/set", doc["cmd_t"]);
    TEST_ASSERT_EQUAL_STRING("den/lamp/avail", doc["avty_t"]);
    TEST_ASSERT_EQUAL_STRING("{{ value_json.state }}", doc["stat_val_tpl"]);
    TEST_ASSERT_EQUAL_STRING("ON", doc["pl_on"]);
    TEST_ASSERT_EQUAL_STRING("OFF", doc["pl_off"]);
    TEST_ASSERT_EQUAL_STRING("den/lamp/state", doc["bri_stat_t"]);
    TEST_ASSERT_EQUAL_STRING("{{ value_json.b }}", doc["bri_val_tpl"]);
    TEST_ASSERT_EQUAL_STRING("den/lamp/set", doc["bri_cmd_t"]);
    TEST_ASSERT_EQUAL_STRING("{\"b\":{{ value }}}", doc["bri_cmd_tpl"]);
    TEST_ASSERT_EQUAL(BRIGHT_MAX, doc["bri_scl"].as<int>());
    TEST_ASSERT_EQUAL_STRING("firelamp_aabbcc", doc["dev"]["ids"][0]);
    TEST_ASSERT_EQUAL_STRING("abc1234", doc["dev"]["sw"]);
}

// The effect goes both ways as the "fx" number firelamp/set and firelamp/state
// already carry; Home Assistant translates through these two templates.
void test_mqtt_discovery_offers_every_effect_by_name() {
    char buf[MQTT_DISCOVERY_BYTES];
    TEST_ASSERT_GREATER_THAN(0, mqttDiscoveryPayload(buf, sizeof(buf), "firelamp_aabbcc", "firelamp", "abc1234"));
    JsonDocument doc;
    TEST_ASSERT_TRUE(deserializeJson(doc, buf) == DeserializationError::Ok);
    TEST_ASSERT_EQUAL_STRING("firelamp/state", doc["fx_stat_t"]);
    TEST_ASSERT_EQUAL_STRING("firelamp/set", doc["fx_cmd_t"]);
    TEST_ASSERT_EQUAL(FX_COUNT, (int)doc["fx_list"].size());
    TEST_ASSERT_EQUAL_STRING("Flames",    doc["fx_list"][FX_FIRE]);
    TEST_ASSERT_EQUAL_STRING("Lava",      doc["fx_list"][FX_LAVA]);
    TEST_ASSERT_EQUAL_STRING("Aurora",    doc["fx_list"][FX_AURORA]);
    TEST_ASSERT_EQUAL_STRING("Fireflies", doc["fx_list"][FX_FIREFLIES]);
    TEST_ASSERT_EQUAL_STRING("Tongues", doc["fx_list"][FX_FIRE_TONGUES]);
    TEST_ASSERT_EQUAL_STRING("{{ ['Flames','Lava','Aurora','Fireflies','Tongues'][value_json.fx] }}", doc["fx_val_tpl"]);
    TEST_ASSERT_EQUAL_STRING("{\"fx\":{{ {'Flames':0,'Lava':1,'Aurora':2,'Fireflies':3,'Tongues':4}[value] }}}", doc["fx_cmd_tpl"]);
    for (int i = 0; i < FX_COUNT; i++) {
        const std::string name = MQTT_FX_NAMES[i];
        TEST_ASSERT_EQUAL_STRING(name.c_str(), doc["fx_list"][i]);
        TEST_ASSERT_TRUE_MESSAGE(name.find_first_of("'\"\\") == std::string::npos, "a name goes into JSON and Jinja literals unescaped");
        const std::string entry = "'" + name + "':" + std::to_string(i);
        TEST_ASSERT_NOT_NULL(strstr(doc["fx_cmd_tpl"].as<const char *>(), entry.c_str()));
    }
}

// Two limits, and PubSubClient reports its own only through publish()'s return.
void test_mqtt_discovery_fits_the_buffers() {
    char buf[MQTT_DISCOVERY_BYTES];
    const std::string longest(MQTT_TEXT_MAX, 'p');
    // A 16-character version: the shipped one is a 7-character short SHA.
    const int n = mqttDiscoveryPayload(buf, sizeof(buf), "firelamp_aabbcc", longest.c_str(), "0123456789abcdef");
    TEST_ASSERT_EQUAL(1116, n);
    TEST_ASSERT_GREATER_OR_EQUAL(100, (int)sizeof(buf) - n);
    TEST_ASSERT_GREATER_OR_EQUAL(256, (int)MQTT_BUFFER_BYTES - (int)mqttPublishBytes(strlen(DISCOVERY_TOPIC), (size_t)n));
    TEST_ASSERT_EQUAL(1107, mqttDiscoveryPayload(buf, sizeof(buf), "firelamp_aabbcc", longest.c_str(), "abc1234"));
    TEST_ASSERT_EQUAL(715, mqttDiscoveryPayload(buf, sizeof(buf), "firelamp_aabbcc", "firelamp", "abc1234"));
}

void test_mqtt_discovery_reports_a_buffer_that_is_too_small() {
    char buf[MQTT_DISCOVERY_BYTES];
    const int n = mqttDiscoveryPayload(buf, sizeof(buf), "firelamp_aabbcc", "firelamp", "abc1234");
    char exact[MQTT_DISCOVERY_BYTES];
    TEST_ASSERT_EQUAL(-1, mqttDiscoveryPayload(exact, (size_t)n, "firelamp_aabbcc", "firelamp", "abc1234"));
    TEST_ASSERT_EQUAL(n, mqttDiscoveryPayload(exact, (size_t)n + 1, "firelamp_aabbcc", "firelamp", "abc1234"));
    TEST_ASSERT_EQUAL(-1, mqttDiscoveryPayload(exact, 0, "firelamp_aabbcc", "firelamp", "abc1234"));
}

// =============================================================================
//  Entry point
// =============================================================================

int main() {
    UNITY_BEGIN();

    RUN_TEST(test_json_escape_empty);
    RUN_TEST(test_json_escape_plain_ascii);
    RUN_TEST(test_json_escape_double_quote);
    RUN_TEST(test_json_escape_backslash);
    RUN_TEST(test_json_escape_newline);
    RUN_TEST(test_json_escape_carriage_return);
    RUN_TEST(test_json_escape_tab);
    RUN_TEST(test_json_escape_control_chars_stripped);
    RUN_TEST(test_json_escape_mixed);
    RUN_TEST(test_json_escape_utf8_passthrough);

    RUN_TEST(test_truncate_empty_string);
    RUN_TEST(test_truncate_ascii_under_limit);
    RUN_TEST(test_truncate_ascii_at_limit);
    RUN_TEST(test_truncate_ascii_over_limit);
    RUN_TEST(test_truncate_limit_zero);
    RUN_TEST(test_truncate_cyrillic_no_split);
    RUN_TEST(test_truncate_mixed_ascii_cyrillic);
    RUN_TEST(test_truncate_three_byte_sequence_no_split);

    RUN_TEST(test_md5_valid_lowercase);
    RUN_TEST(test_md5_valid_uppercase);
    RUN_TEST(test_md5_too_short);
    RUN_TEST(test_md5_too_long);
    RUN_TEST(test_md5_invalid_char);
    RUN_TEST(test_md5_empty);

    RUN_TEST(test_newer_build_both_ci_remote_ahead);
    RUN_TEST(test_newer_build_both_ci_same);
    RUN_TEST(test_newer_build_both_ci_remote_behind);
    RUN_TEST(test_newer_build_remote_dev_sha_differs);
    RUN_TEST(test_newer_build_remote_dev_sha_same);
    RUN_TEST(test_offered_build_without_a_record_is_just_a_newer_build);
    RUN_TEST(test_offered_build_skips_the_rolled_back_one_and_older);
    RUN_TEST(test_offered_build_record_is_moot_once_a_newer_build_runs);
    RUN_TEST(test_offered_build_remote_without_a_number_is_not_suppressed);
    RUN_TEST(test_rollback_boot_reports_once_and_stays_restored);
    RUN_TEST(test_rollback_boot_never_reads_a_dump_twice_that_took_the_boot_down);
    RUN_TEST(test_rollback_boot_another_image_drops_the_record);
    RUN_TEST(test_rollback_boot_without_a_record_does_nothing);
    RUN_TEST(test_stall_watch_fires_once_at_the_limit);
    RUN_TEST(test_stall_watch_progress_restarts_the_clock_and_disarm_stops_it);
    RUN_TEST(test_stall_watch_survives_the_millis_wrap);

    RUN_TEST(test_palette_contrast_zero_i0_stays_black);
    RUN_TEST(test_palette_contrast_zero_nonzero_i_full_bright);
    RUN_TEST(test_palette_normal_contrast_midpoint);
    RUN_TEST(test_heat_ramp_upper_seam_drops_to_mid_on_purpose);
    RUN_TEST(test_heat_ramp_lower_seam_stays_dark_on_purpose);
    RUN_TEST(test_bright_to_raw_zero_is_off);
    RUN_TEST(test_bright_to_raw_full_is_255);
    RUN_TEST(test_bright_to_raw_low_clamps_to_floor);
    RUN_TEST(test_bright_to_raw_is_monotonic);

    RUN_TEST(test_convect_uniform_field_stays_uniform);
    RUN_TEST(test_convect_weights_the_nearer_row_more);
    RUN_TEST(test_convect_stays_between_its_inputs_and_is_monotonic);
    RUN_TEST(test_cool_band_centred_on_setting_and_clamped_at_both_ends);
    RUN_TEST(test_cool_band_is_never_empty);
    RUN_TEST(test_cool_max_has_a_floor_and_grows_with_the_draw);
    RUN_TEST(test_higher_cooling_setting_raises_every_row_ceiling);
    RUN_TEST(test_spark_base_rows_within_grid);
    RUN_TEST(test_spark_heat_range_positive);
    RUN_TEST(test_overlay_bars_are_lit_in_every_theme);
    RUN_TEST(test_overlay_bars_look_unchanged_at_default_contrast);
    RUN_TEST(test_effective_blend_lifts_only_blend_zero_and_only_during_warm_up);
    RUN_TEST(test_fire_blend_step_is_effective_blend_then_a_saturating_count);
    RUN_TEST(test_blend_zero_replaces_the_overlay_frame_then_freezes_the_flames);
    RUN_TEST(test_fire_step_on_random8_is_the_fire_it_replaced_bit_for_bit);
    RUN_TEST(test_fire_step_discards_the_stir_draws_before_that_cell_and_nowhere_else);
    RUN_TEST(test_xoshiro128_is_the_published_generator);
    RUN_TEST(test_tongue_step_is_the_studied_model_bit_for_bit);
    RUN_TEST(test_tongue_sway_reaches_the_tube_both_ways_and_never_wraps_twice);
    RUN_TEST(test_tongues_bend_and_the_bends_rise);
    RUN_TEST(test_tongue_mode_table_is_the_modulo_it_replaced);
    RUN_TEST(test_tongues_are_as_bright_and_as_tall_as_the_fire);
    RUN_TEST(test_tongues_have_no_column_comb_at_the_base);
    RUN_TEST(test_tongues_burn_on_an_ember_bed_that_goes_out_with_sparking);
    RUN_TEST(test_tongue_gust_ends_on_its_target);
    RUN_TEST(test_tongue_gust_blows_both_ways_and_rests_half_the_time);

    RUN_TEST(test_mqtt_bright_only_mid);
    RUN_TEST(test_mqtt_bright_zero_does_not_update_last_b);
    RUN_TEST(test_mqtt_bright_clamped_high);
    RUN_TEST(test_mqtt_bright_clamped_low);
    RUN_TEST(test_mqtt_off_saves_cur_bright);
    RUN_TEST(test_mqtt_off_cur_bright_zero_no_save);
    RUN_TEST(test_mqtt_on_restores_last_b);
    RUN_TEST(test_mqtt_on_already_on_no_change);
    RUN_TEST(test_mqtt_on_last_b_zero_uses_default);
    RUN_TEST(test_mqtt_b_and_off_saves_new_b_as_last_b);
    RUN_TEST(test_mqtt_b_and_on_skips_on_restore);
    RUN_TEST(test_mqtt_neither_b_nor_state);
    RUN_TEST(test_mqtt_huge_b_is_full_brightness_not_off);
    RUN_TEST(test_mqtt_b_clamps_low_and_truncates);
    RUN_TEST(test_us_ema_first_sample_is_the_average);
    RUN_TEST(test_us_ema_weighs_one_frame_at_one_sixteenth);
    RUN_TEST(test_us_ema_settles_exactly_on_a_steady_input_from_both_sides);
    RUN_TEST(test_us_ema_stays_between_its_samples);
    RUN_TEST(test_us_ema_clamps_instead_of_overflowing);
    RUN_TEST(test_fps_is_derived_from_the_frame_period_in_tenths);
    RUN_TEST(test_overlay_frames_count_toward_no_effect);
    RUN_TEST(test_only_the_time_based_effects_render_during_the_show);
    RUN_TEST(test_restart_blank_is_acknowledged_only_after_black_frames_in_a_row);
    RUN_TEST(test_a_serial_frame_is_shown_by_led_task_with_nothing_but_the_copy);
    RUN_TEST(test_an_overlapped_frame_goes_to_show_task_and_is_awaited_before_the_next_copy);
    RUN_TEST(test_a_serial_frame_after_an_overlapped_one_awaits_it_and_keeps_the_latch_gap);
    RUN_TEST(test_restart_blank_is_acknowledged_after_black_frames_led_task_sent_to_the_end);
    RUN_TEST(test_hand_off_keeps_one_task_in_fastled_and_the_latch_gap_in_any_order_of_frames);
    RUN_TEST(test_frame_stats_period_is_show_to_show_when_render_overlaps_it);
    RUN_TEST(test_frame_stats_split_render_show_and_period);
    RUN_TEST(test_frame_stats_are_unaffected_by_the_micros_wrap);
    RUN_TEST(test_frame_stats_keep_one_render_average_per_effect);
    RUN_TEST(test_frame_stats_peak_shows_at_once_and_expires_within_two_windows);
    RUN_TEST(test_frame_stats_peak_window_is_exactly_two_buckets);

    RUN_TEST(test_tube_dx_wraps_the_short_way_round);
    RUN_TEST(test_pixel_index_puts_the_base_row_at_the_end_of_the_strip);
    RUN_TEST(test_frame_dt_caps_a_pause_and_survives_the_millis_wrap);
    RUN_TEST(test_blend_for_dt_is_the_tuned_amount_at_the_reference_period);
    RUN_TEST(test_blend_for_dt_is_never_more_than_the_tuned_amount);
    RUN_TEST(test_blend_for_dt_keeps_the_smoothing_time_at_a_higher_frame_rate);
    RUN_TEST(test_rand_range_spans_exactly_lo_to_hi);
    RUN_TEST(test_add_sat_clips_at_white);
    RUN_TEST(test_lava_field_is_seamless_across_the_tube_join);
    RUN_TEST(test_lava_blob_centre_is_wax_and_far_liquid_is_not);
    RUN_TEST(test_lava_two_nearby_blobs_merge);
    RUN_TEST(test_lava_pool_covers_the_base_and_fades_above_it);
    RUN_TEST(test_lava_wobble_stays_within_the_pool_bound);
    RUN_TEST(test_lava_step_keeps_blobs_on_the_tube);
    RUN_TEST(test_lava_wax_is_never_dark_in_any_theme);
    RUN_TEST(test_lava_liquid_is_dim_and_lit_from_below);
    RUN_TEST(test_lava_colour_brightens_monotonically_into_a_blob);
    RUN_TEST(test_lava_colour_shortcuts_change_no_value);
    RUN_TEST(test_lava_render_is_the_plain_colour_of_the_plain_field);
    RUN_TEST(test_lava_start_up_keeps_every_blob_inside_its_ranges);
    RUN_TEST(test_aurora_waves_are_seamless_across_the_tube_join);
    RUN_TEST(test_aurora_curtain_has_open_sky_and_full_curtain);
    RUN_TEST(test_aurora_hem_stays_on_the_lamp);
    RUN_TEST(test_aurora_light_peaks_at_the_hem_and_fades_both_ways);
    RUN_TEST(test_aurora_ray_shimmer_stays_in_range);
    RUN_TEST(test_aurora_open_sky_is_only_the_dim_sky_colour);
    RUN_TEST(test_aurora_curtain_is_bright_at_the_hem_in_every_theme);
    RUN_TEST(test_aurora_colour_shifts_from_body_to_top_with_height);
    RUN_TEST(test_aurora_is_not_too_dark_to_see);
    RUN_TEST(test_aurora_visibly_moves);
    RUN_TEST(test_aurora_render_is_the_plain_forms_plus_the_stars);
    RUN_TEST(test_aurora_surge_sweeps_and_fades);
    RUN_TEST(test_aurora_surge_band_travels_and_alternates_direction);
    RUN_TEST(test_fly_glow_rises_peaks_fades_and_keeps_an_ember);
    RUN_TEST(test_fly_step_wraps_round_the_tube_and_bounces_off_top_and_bottom);
    RUN_TEST(test_fly_wander_step_is_unchanged_at_the_reference_period);
    RUN_TEST(test_fly_wander_step_is_the_geometric_mean_of_dt_and_the_reference_period);
    RUN_TEST(test_fly_wander_per_second_does_not_depend_on_the_frame_rate);
    RUN_TEST(test_fly_halo_is_half_at_its_radius_and_negligible_at_reach);
    RUN_TEST(test_fly_light_is_dark_when_off_and_whitens_at_full_flash);
    RUN_TEST(test_fireflies_are_not_too_dark_to_see);
    RUN_TEST(test_fireflies_visibly_move_and_flash);
    RUN_TEST(test_fly_render_lights_only_the_window_round_a_fly);
    RUN_TEST(test_fly_start_up_keeps_every_fly_inside_its_ranges);
    RUN_TEST(test_effect_clocks_stay_smooth_after_months_of_uptime);
    RUN_TEST(test_wrap_phase_stays_within_two_pi);
    RUN_TEST(test_per_frame_phase_helpers_equal_the_plain_forms);
    RUN_TEST(test_lava_blob_phases_stay_wrapped_and_motion_stays_continuous);
    RUN_TEST(test_boot_brightness_scale_matches_applied_raw_for_every_saved_brightness);
    RUN_TEST(test_fly_flash_is_always_shorter_than_its_cycle);
    RUN_TEST(test_mqtt_number_from_text_accepts_decimal_numbers);
    RUN_TEST(test_mqtt_number_from_text_rejects_everything_else);
    RUN_TEST(test_mqtt_number_from_text_has_no_length_cap_and_saturates_above_float);
    RUN_TEST(test_mqtt_number_from_text_matches_strtod);
    RUN_TEST(test_json_number_accepts_numbers_and_numeric_strings);
    RUN_TEST(test_json_number_ignores_null_bool_containers_and_bad_strings);
    RUN_TEST(test_lamp_host_accepts_the_lamps_own_names_and_address);
    RUN_TEST(test_lamp_host_accepts_port_80_and_no_other_port);
    RUN_TEST(test_lamp_host_ignores_case);
    RUN_TEST(test_lamp_host_accepts_one_trailing_dot);
    RUN_TEST(test_lamp_host_refuses_lookalike_names);
    RUN_TEST(test_lamp_host_accepts_only_the_lamps_current_address);
    RUN_TEST(test_lamp_host_refuses_an_empty_or_missing_host);
    RUN_TEST(test_mqtt_password_is_kept_only_while_the_broker_stays);
    RUN_TEST(test_mqtt_password_typed_is_stored_and_dash_clears);
    RUN_TEST(test_mqtt_discovery_is_valid_json_with_the_light_and_its_topics);
    RUN_TEST(test_mqtt_discovery_offers_every_effect_by_name);
    RUN_TEST(test_mqtt_discovery_fits_the_buffers);
    RUN_TEST(test_mqtt_discovery_reports_a_buffer_that_is_too_small);

    return UNITY_END();
}
