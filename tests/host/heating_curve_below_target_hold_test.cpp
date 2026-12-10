#include <assert.h>
#include <math.h>
#include <stdint.h>

#include "../../openquatt/includes/control/oq_heating_curve_logic.h"
#include "../../openquatt/includes/control/oq_thermal_request_logic.h"
namespace {
using namespace oq_curve;

NearTargetHoldInput hold_input(int requested, int applied, float error_c,
                               uint32_t since_change_ms = kNearTargetShedHoldMs) {
  return {requested, applied, true, true, error_c, false, false, false, true, since_change_ms};
}

void test_since_change() {
  // A zero stamp means no change since boot; the elapsed time survives a millis() wrap.
  assert(since_change_ms(5000U, 0U) == UINT32_MAX);
  assert(since_change_ms(5000U, 2000U) == 3000U);
  assert(since_change_ms(1000U, UINT32_MAX - 999U) == 2000U);
}

void test_hold_rule() {
  // From below target until the hold band above it, a running unit keeps its level, however long ago it
  // last changed.
  assert(hold_level_near_target(hold_input(2, 4, 0.3f)) == 4);
  assert(hold_level_near_target(hold_input(1, 4, 0.05f, UINT32_MAX)) == 4);
  assert(hold_level_near_target(hold_input(1, 4, 0.0f, UINT32_MAX)) == 4);
  assert(hold_level_near_target(hold_input(1, 4, -0.15f, UINT32_MAX)) == 4);
  // Beyond the hold band it sheds once the last change is a near-target hold ago.
  assert(hold_level_near_target(hold_input(2, 4, -kNearTargetHoldBandC, kNearTargetShedHoldMs - 1U)) == 4);
  assert(hold_level_near_target(hold_input(2, 4, -kNearTargetHoldBandC)) == 2);
  assert(hold_level_near_target(hold_input(3, 4, -0.45f, 30000U)) == 4);
  // Further above target the request passes at once; the profile down hold then applies.
  assert(hold_level_near_target(hold_input(1, 4, -kNearTargetShedBandC, 0U)) == 1);
  assert(hold_level_near_target(hold_input(1, 4, -1.0f, 0U)) == 1);
  // Well below target a held or steady unit asks one level more; the profile up hold paces it.
  assert(hold_level_near_target(hold_input(2, 4, kNearTargetClimbErrorC + 0.05f)) == 5);
  assert(hold_level_near_target(hold_input(4, 4, 0.6f)) == 5);
  assert(hold_level_near_target(hold_input(4, 4, kNearTargetClimbErrorC)) == 4);
  // Upward requests pass unchanged.
  assert(hold_level_near_target(hold_input(6, 4, 0.6f)) == 6);
  assert(hold_level_near_target(hold_input(5, 4, 0.1f)) == 5);
  // No climb without an allowed next level or during a defrost.
  auto in = hold_input(4, 4, 0.6f);
  in.next_level_valid = false;
  assert(hold_level_near_target(in) == 4);
  in = hold_input(2, 4, 0.6f);
  in.defrost = true;
  assert(hold_level_near_target(in) == 4);
  // No request (stop) or no running unit: nothing to hold.
  assert(hold_level_near_target(hold_input(0, 4, 0.6f)) == 0);
  assert(hold_level_near_target(hold_input(2, 0, 0.6f)) == 2);
  // An invalid supply error, an active power limiter, a fixed level or an applied level that is no
  // longer allowed passes the request, in both directions.
  assert(hold_level_near_target(hold_input(2, 4, NAN)) == 2);
  for (int requested : {2, 4}) {
    in = hold_input(requested, 4, 0.6f);
    in.power_limited = true;
    assert(hold_level_near_target(in) == requested);
    in = hold_input(requested, 4, 0.6f);
    in.fixed_level = true;
    assert(hold_level_near_target(in) == requested);
    in = hold_input(requested, 4, 0.6f);
    in.applied_level_valid = false;
    assert(hold_level_near_target(in) == requested);
    in = hold_input(requested, 4, 0.6f);
    in.allowed = false;
    assert(hold_level_near_target(in) == requested);
  }
}

void test_hold_waits_for_shed_after_recovery() {
  NearTargetRecoveryState state;
  // MAINTAIN allows the hold; RECOVERY does not.
  assert(near_target_hold_allowed(state, 2, 3));
  assert(!near_target_hold_allowed(state, 1, 3));
  assert(!near_target_hold_allowed(state, 1, 7));
  // Back in MAINTAIN on the level RECOVERY climbed to: no hold until one level above the entry level.
  assert(!near_target_hold_allowed(state, 2, 7));
  assert(!near_target_hold_allowed(state, 2, 5));
  assert(near_target_hold_allowed(state, 2, 4));
  assert(near_target_hold_allowed(state, 2, 7));
  // RECOVERY that did not climb past one level above its entry leaves the hold on.
  assert(!near_target_hold_allowed(state, 1, 4));
  assert(near_target_hold_allowed(state, 2, 5));
  // A start straight into RECOVERY waits until the unit is back at the lowest level.
  state = {};
  assert(!near_target_hold_allowed(state, 0, 0));
  assert(!near_target_hold_allowed(state, 1, 0));
  assert(!near_target_hold_allowed(state, 2, 6));
  assert(near_target_hold_allowed(state, 2, 1));
  // A stop clears a pending shed.
  state = {};
  near_target_hold_allowed(state, 1, 2);
  assert(!near_target_hold_allowed(state, 2, 8));
  assert(!near_target_hold_allowed(state, 0, 0));
  assert(near_target_hold_allowed(state, 2, 6));
  // RECOVERY that ends in a stop or runout still leaves the shed pending.
  state = {};
  near_target_hold_allowed(state, 1, 2);
  assert(!near_target_hold_allowed(state, 0, 8));
  assert(!near_target_hold_allowed(state, 2, 8));
  assert(near_target_hold_allowed(state, 2, 3));
  // RECOVERY that starts again before the shed takes its own entry level (the deep-start scenario
  // below needs this to settle).
  state = {};
  near_target_hold_allowed(state, 1, 0);
  assert(!near_target_hold_allowed(state, 2, 6));
  assert(!near_target_hold_allowed(state, 2, 4));
  assert(!near_target_hold_allowed(state, 1, 4));
  assert(!near_target_hold_allowed(state, 2, 6));
  assert(near_target_hold_allowed(state, 2, 5));
}

// What the controller sees: the unit outlet (first order), pipe transport delay to the supply
// sensor and the sensor's own lag. The field fallback sensor is the HP2 outlet (no pipe, no lag);
// an indoor pipe sensor adds both.
struct Plant {
  float unit_tau_s;
  uint32_t dead_s;
  float sensor_tau_s;
  float level_step_c = 0.0f;  // > 0: every level adds this much supply instead of the field plateaus
};

struct Scenario {
  float target_c;
  float start_supply_c;
  int start_level;
  int start_regime;
};

struct SimResult {
  int level_changes = 0;
  int recovery_entries = 0;
  int min_level = 99;
  int max_level = 0;
  float max_overshoot_c = -100.0f;  // sensed, over the whole run
  float mean_error_c = 0.0f;        // sensed target minus supply, from measure_from_s
  bool stopped = false;
};

// Closed loop around decide_demand, the hold and the level slew. Calibrated on the night of
// 10 to 11 Dec 2026: Stable, one unit, outside ~3.5 C, target 31 C, room 20.8 C below a 22 C
// setpoint (so only the hard overshoot can stop). Measured plateaus L2 29.8, L3 ~30.35,
// L4 ~30.75 C; the outlet answered a level step within a minute. Higher plateaus and level powers
// are extrapolated. Dispatch is reduced to the level whose power is closest to demand/max of the
// top level. Level counts are taken from measure_from_s.
SimResult simulate(bool with_hold, const Plant& plant, const Scenario& scenario, uint32_t duration_s,
                   uint32_t measure_from_s, const char* profile = "Stable") {
  constexpr int kLevels = 10;
  float plateau_c[kLevels + 1] = {0.0f, 29.2f, 29.8f, 30.35f, 30.75f, 31.15f, 31.5f, 31.8f, 32.1f, 32.4f, 32.7f};
  if (plant.level_step_c > 0.0f)
    for (int level = 1; level <= kLevels; ++level) plateau_c[level] = 30.75f + plant.level_step_c * (level - 4);
  const float power_w[kLevels + 1] = {0.0f,    2000.0f, 2400.0f, 2850.0f, 3300.0f, 3750.0f,
                                      4200.0f, 4600.0f, 5000.0f, 5400.0f, 5800.0f};
  constexpr uint32_t kTickS = 5;
  constexpr uint32_t kHistory = 64;
  const auto tuning = control_profile(profile);

  DemandInput in{};
  in.supply_target_c = scenario.target_c;
  in.room_c = 20.8f;
  in.room_setpoint_c = 22.0f;
  in.room_data_fresh = true;
  in.demand_max = 20;
  DemandState state{true, 0, 0, false, false, scenario.start_regime};
  float outlet_c = scenario.start_supply_c;
  float sensor_c = scenario.start_supply_c;
  int applied = scenario.start_level;
  uint32_t last_change_ms = 0;
  NearTargetRecoveryState recovery_state;
  float outlet_history[kHistory];
  for (float& value : outlet_history) value = outlet_c;
  const uint32_t dead_ticks = plant.dead_s / kTickS;
  assert(dead_ticks < kHistory);
  SimResult result;
  float error_sum_c = 0.0f;
  int error_samples = 0;

  for (uint32_t t = 0, tick = 0; t < duration_s; t += kTickS, ++tick) {
    const uint32_t now_ms = 1000U + t * 1000U;
    const float sensed_c = roundf(sensor_c * 8.0f) / 8.0f;  // 0.125 K steps, as the HP water-out sensor
    const float error_c = in.supply_target_c - sensed_c;
    in.now_ms = now_ms;
    in.supply_c = sensed_c;
    // The PID stays saturated below target (seen as demand 20); above target it falls away.
    in.pid_output = error_c > 0.0f ? 1.0f : 0.2f;
    in.applied_total_level = applied;
    const auto out = decide_demand(in, tuning, state);
    assert(out.valid);
    const bool entered = state.regime_code != 1 && out.next.regime_code == 1;
    state = out.next;
    if (!state.heat_request_active) {
      result.stopped = true;
      break;
    }

    const float target_w = out.demand_continuous / in.demand_max * power_w[kLevels];
    int requested = 1;
    for (int level = 2; level <= kLevels; ++level)
      if (fabsf(power_w[level] - target_w) < fabsf(power_w[requested] - target_w)) requested = level;
    if (with_hold) {
      const bool allowed = near_target_hold_allowed(recovery_state, state.regime_code, applied);
      requested = hold_level_near_target({requested, applied, true, applied < kLevels, error_c, false, false, false,
                                          allowed, since_change_ms(now_ms, last_change_ms)});
    }
    const uint32_t up_hold_ms =
        static_cast<uint32_t>(state.regime_code == 1 ? tuning.recovery_up_hold_s : tuning.steady_up_hold_s) * 1000U;
    const uint32_t down_hold_ms = static_cast<uint32_t>(tuning.steady_down_hold_s) * 1000U;
    const int next =
        oq_request::limit_level_slew(requested, applied, false, now_ms, last_change_ms, up_hold_ms, down_hold_ms);
    const bool measuring = t >= measure_from_s;
    if (next != applied) {
      applied = next;
      last_change_ms = now_ms;
      if (measuring) ++result.level_changes;
    }
    if (sensed_c - in.supply_target_c > result.max_overshoot_c) result.max_overshoot_c = sensed_c - in.supply_target_c;
    if (measuring) {
      if (entered) ++result.recovery_entries;
      error_sum_c += error_c;
      ++error_samples;
      if (applied < result.min_level) result.min_level = applied;
      if (applied > result.max_level) result.max_level = applied;
    }
    outlet_c += (plateau_c[applied] - outlet_c) * (static_cast<float>(kTickS) / plant.unit_tau_s);
    outlet_history[tick % kHistory] = outlet_c;
    const float at_sensor_c = tick >= dead_ticks ? outlet_history[(tick - dead_ticks) % kHistory] : outlet_c;
    sensor_c = plant.sensor_tau_s > 0.0f
                   ? sensor_c + (at_sensor_c - sensor_c) * (static_cast<float>(kTickS) / plant.sensor_tau_s)
                   : at_sensor_c;
  }
  if (error_samples > 0) result.mean_error_c = error_sum_c / static_cast<float>(error_samples);
  return result;
}

constexpr uint32_t kDurationS = 3U * 3600U;
constexpr uint32_t kMeasureFromS = 3600U;
const Scenario kScenarios[] = {
    {31.0f, 29.8f, 2, 2},  // the field night: L4 just short of the target
    {30.0f, 27.0f, 1, 0},  // cold start, L2 just short
    {31.5f, 28.0f, 1, 0},  // L6 right at the target
    {32.0f, 26.0f, 1, 0},  // deep start, L7 just short
    {30.6f, 29.0f, 1, 0},  // L3 just short, L4 just above
};

void test_field_night_sawtooth_and_hold() {
  const Plant outlet_sensor{45.0f, 0U, 0.0f};
  // Without the hold the loop reproduces the field sawtooth: RECOVERY every cycle, wide level swings.
  const auto before = simulate(false, outlet_sensor, kScenarios[0], kDurationS, kMeasureFromS);
  assert(!before.stopped && before.recovery_entries >= 5 && before.max_level - before.min_level >= 2);
  // With the hold every scenario settles: no RECOVERY, at most adjacent levels, no real overshoot, and
  // on a level that keeps the supply within the climb error of the target.
  for (const auto& scenario : kScenarios) {
    const auto after = simulate(true, outlet_sensor, scenario, kDurationS, kMeasureFromS);
    assert(!after.stopped && after.recovery_entries == 0 && after.level_changes <= 2);
    assert(after.max_level - after.min_level <= 1 && after.max_overshoot_c <= 0.3f);
    assert(after.mean_error_c <= kNearTargetClimbErrorC &&
           after.mean_error_c < simulate(false, outlet_sensor, scenario, kDurationS, kMeasureFromS).mean_error_c);
  }
}

// Without the hold the loop cycles with every sensor below. With it the supply sits closer to target on
// average, with no more RECOVERY entries, and the sensed overshoot stays well clear of the hard stop.
void assert_no_worse(const Plant& plant, const Scenario& scenario, float max_overshoot_c) {
  const auto before = simulate(false, plant, scenario, kDurationS, kMeasureFromS);
  const auto after = simulate(true, plant, scenario, kDurationS, kMeasureFromS);
  assert(!after.stopped && after.max_overshoot_c < max_overshoot_c);
  assert(after.recovery_entries <= before.recovery_entries && after.mean_error_c <= before.mean_error_c);
  assert(after.level_changes <= before.level_changes + before.level_changes * 15 / 100);
}

void test_indoor_supply_sensor() {
  // An indoor pipe sensor: pipe delay plus a strap-on or pocket sensor lag. Up to a minute of each,
  // every scenario settles within the climb error of the target.
  for (const Plant& plant : {Plant{45.0f, 30U, 60.0f}, Plant{45.0f, 60U, 60.0f}}) {
    for (const auto& scenario : kScenarios) {
      const auto after = simulate(true, plant, scenario, kDurationS, kMeasureFromS);
      assert(!after.stopped && after.recovery_entries == 0 && after.level_changes <= 2);
      assert(after.max_overshoot_c < 1.1f && after.mean_error_c <= kNearTargetClimbErrorC);
    }
  }
  // With two minutes of sensor lag RECOVERY can overclimb into a scenario that keeps cycling.
  for (const Plant& plant : {Plant{45.0f, 60U, 120.0f}, Plant{45.0f, 90U, 120.0f}}) {
    for (const auto& scenario : kScenarios) assert_no_worse(plant, scenario, 1.1f);
  }
}

void test_extreme_lag_stays_below_hard_stop() {
  // Minutes of delay: some cycling remains, never worse than without the hold.
  const auto stable = control_profile("Stable");
  for (const Plant& plant : {Plant{45.0f, 120U, 180.0f}, Plant{240.0f, 180U, 0.0f}}) {
    for (const auto& scenario : kScenarios)
      assert_no_worse(plant, scenario, hard_overshoot_delta_c(stable.stop_delta_c) - 0.5f);
  }
}
void test_recovery_overclimb_is_not_held() {
  // With a lagging sensor RECOVERY climbs past the level that holds the target. Holding that level until
  // the sensor shows the overshoot pushed the peak towards the hard stop, most with the faster profiles.
  // After RECOVERY the hold waits until the unit has shed back, so the peak is never higher than without it.
  for (const char* profile : {"Stable", "Balanced", "Comfort"}) {
    for (float level_step_c : {0.6f, 1.0f}) {
      for (Plant plant : {Plant{45.0f, 60U, 120.0f}, Plant{45.0f, 120U, 240.0f}}) {
        plant.level_step_c = level_step_c;
        for (const auto& scenario : kScenarios) {
          const auto before = simulate(false, plant, scenario, kDurationS, kMeasureFromS, profile);
          const auto after = simulate(true, plant, scenario, kDurationS, kMeasureFromS, profile);
          assert(!after.stopped && after.max_overshoot_c <= before.max_overshoot_c);
        }
      }
    }
  }
}
}  // namespace
int main() {
  test_since_change();
  test_hold_rule();
  test_hold_waits_for_shed_after_recovery();
  test_field_night_sawtooth_and_hold();
  test_indoor_supply_sensor();
  test_extreme_lag_stays_below_hard_stop();
  test_recovery_overclimb_is_not_held();
  return 0;
}
