#include <assert.h>
#include <math.h>
#include <stdint.h>

#include "../../openquatt/includes/control/oq_heating_curve_logic.h"
namespace {
using namespace oq_curve;
bool near(float actual, float expected) { return fabsf(actual - expected) < 0.001f; }
ControlProfileTuning tuning() { return control_profile("Balanced"); }
DemandInput input() { return {1000U, 0.5f, 35.0f, 34.0f, 20.0f, 20.5f, false, false, 0, 20}; }
DemandState active(int regime = 2) { return {true, 0, 0, false, false, regime}; }

void test_restart_matrix() {
  struct Case {
    bool below, locked, fresh;
    float room;
    bool restart, room_block, lock_block;
    RestartReason reason;
  };
  const Case cases[] = {
      {true, false, true, 23.4f, false, true, false, RESTART_NONE},
      {true, true, true, 23.4f, false, true, false, RESTART_NONE},
      // The off-time lock also holds a room-demand restart and a deep supply undershoot.
      {false, true, true, 20.0f, false, false, true, RESTART_NONE},
      {false, false, true, 20.0f, true, false, false, RESTART_ROOM_DEMAND},
      {true, false, false, 23.4f, true, false, false, RESTART_WATER_BAND},
      {true, true, false, 19.0f, false, false, true, RESTART_NONE},
      {true, true, true, 20.5f, false, false, true, RESTART_NONE},
      {true, false, true, 20.5f, true, false, false, RESTART_WATER_BAND},
      {false, false, true, 23.4f, false, false, false, RESTART_NONE},
      {true, false, true, NAN, true, false, false, RESTART_WATER_BAND},
      {true, false, true, INFINITY, true, false, false, RESTART_WATER_BAND},
  };
  for (const auto& test : cases) {
    const auto out = evaluate_restart(test.below, test.locked, test.fresh, test.room, 20.5f, 0.3f, 0.05f);
    assert(out.restart == test.restart && out.blocked_by_room == test.room_block &&
           out.blocked_by_off_lock == test.lock_block && out.reason == test.reason);
  }
}
void test_reset_and_power_cap() {
  float continuous = 12.0f;
  int demand = 8, pre = 7, regime = 2;
  bool heat = true, inhibit = true, room_block = true;
  uint32_t arm = 100, off = 200, recovery_arm = 300;
  reset_control_state(continuous, demand, pre, heat, arm, off, inhibit, room_block, regime, recovery_arm);
  assert(isnan(continuous) && demand == 0 && pre == 0 && !heat && arm == 0 && off == 0 && !inhibit && !room_block &&
         regime == 0 && recovery_arm == 0);
  const float capped = power_capped_demand_u(18.0f, 8, 20);
  assert(capped == 0.4f && lroundf(capped * 10.0f) == 4);
  assert(phase_target_power_w(true, capped, 10000.0f, 18000.0f) == 4000.0f);
  assert(phase_target_power_w(false, capped, 10000.0f, 18000.0f) == 7200.0f);
  assert(power_capped_demand_u(6.0f, 8, 20) == 0.3f && power_capped_demand_u(18.0f, 0, 20) == 0);
  assert(power_capped_demand_u(NAN, 8, 20) == 0 && power_capped_demand_u(INFINITY, 8, 20) == 0);
}
void test_capped_demand_rundown() {
  int previous_capped = 0;
  // A stable electrical cap must not keep restarting the Duo enable hold.
  for (int tick = 0; tick < 8; ++tick) assert(!update_demand_rundown(std::min(18, 16), previous_capped));
  // A tighter cap is a real reduction, but only for the transition itself.
  assert(update_demand_rundown(std::min(18, 15), previous_capped));
  assert(!update_demand_rundown(std::min(18, 15), previous_capped));
  assert(!update_demand_rundown(std::min(17, 15), previous_capped));
  // Falling demand below the cap and a full stop still count as rundown.
  assert(update_demand_rundown(std::min(14, 15), previous_capped));
  assert(update_demand_rundown(0, previous_capped));
  assert(!update_demand_rundown(0, previous_capped));
  assert(!update_demand_rundown(std::min(18, 16), previous_capped));
}
void test_oil_return_hold_and_rollover() {
  auto out = update_oil_return_hold(100U, true, 0, 180000U);
  assert(out.mask_active && out.hold_until_ms == 180100U);
  assert(update_oil_return_hold(180099U, false, out.hold_until_ms, 180000U).mask_active);
  out = update_oil_return_hold(180100U, false, out.hold_until_ms, 180000U);
  assert(!out.mask_active && out.hold_until_ms == 0);
  out = update_oil_return_hold(UINT32_MAX - 179999U, true, 0, 180000U);
  assert(out.mask_active && out.hold_until_ms == 1U);
  assert(update_oil_return_hold(0U, false, out.hold_until_ms, 180000U).mask_active);
  assert(!update_oil_return_hold(1U, false, out.hold_until_ms, 180000U).mask_active);
  assert(!update_oil_return_hold(UINT32_MAX - 10U, false, 0, 180000U).mask_active);
}
void test_invalid_inputs_fail_closed() {
  const float bad[] = {NAN, INFINITY, -INFINITY};
  float DemandInput::* fields[] = {&DemandInput::pid_output, &DemandInput::supply_target_c, &DemandInput::supply_c};
  for (float value : bad) {
    for (auto field : fields) {
      auto in = input();
      in.*field = value;
      const auto out = decide_demand(in, tuning(), active(1));
      assert(!out.valid && isnan(out.demand_continuous) && out.demand == 0 && !out.next.heat_request_active);
    }
  }
  auto invalid_tuning = tuning();
  invalid_tuning.recovery_enter_c = NAN;
  assert(!decide_demand(input(), invalid_tuning, active()).valid);
  auto invalid_max = input();
  invalid_max.demand_max = 0;
  assert(!decide_demand(invalid_max, tuning(), active()).valid);
}
// An invalid reading stops heating without a stop rule, but the off-time lock still starts there.
void test_invalid_input_starts_off_lock() {
  const auto t = tuning();
  auto in = input();
  in.room_data_fresh = true;
  in.room_c = 20.0f;
  in.supply_c = NAN;
  in.now_ms = 50000U;
  auto out = decide_demand(in, t, active(2));
  assert(!out.valid && !out.next.heat_request_active && out.next.off_since_ms == 50000U);
  // While stopped, an earlier stop time is kept.
  in.now_ms = 60000U;
  out = decide_demand(in, t, out.next);
  assert(out.next.off_since_ms == 50000U);
  // The reading returns at once, far below target with a cold room: no restart before the lock ends.
  in.supply_c = in.supply_target_c - 1.7f;
  in.now_ms = 70000U;
  out = decide_demand(in, t, out.next);
  assert(!out.next.heat_request_active && out.next.restart_inhibit_active);
  in.now_ms = 50000U + t.off_reentry_min_ms;
  out = decide_demand(in, t, out.next);
  assert(out.next.heat_request_active && out.restart_reason == RESTART_ROOM_DEMAND);
  // The runtime's reset path uses the same rule.
  auto lock = off_lock_after_invalid_input(true, {}, false, 0);
  assert(lock.off_since_ms == UINT32_MAX && lock.runout == RUNOUT_NONE);
  lock = off_lock_after_invalid_input(false, {1234U, RUNOUT_NONE}, true, 99999U);
  assert(lock.off_since_ms == 1234U && lock.runout == RUNOUT_NONE);
  lock = off_lock_after_invalid_input(false, {0, RUNOUT_NONE}, false, 99999U);
  assert(lock.off_since_ms == 0);
}
// A glitch while the compressor keeps running resumes the request without a compressor cycle; a
// glitch that outlasts the compressor locks from the compressor stop.
void test_invalid_input_runout() {
  const auto t = tuning();
  auto in = input();
  in.room_data_fresh = true;
  in.room_c = 20.5f;  // at setpoint: no room or water restart condition
  in.compressor_active = true;
  in.supply_c = NAN;
  in.now_ms = 50000U;
  auto out = decide_demand(in, t, active(2));
  assert(!out.next.heat_request_active && out.next.runout == RUNOUT_AFTER_INPUT_STOP);
  in.supply_c = in.supply_target_c;
  in.now_ms = 60000U;
  out = decide_demand(in, t, out.next);
  assert(out.valid && out.next.heat_request_active && out.restart_reason == RESTART_INPUT_RECOVERED);
  assert(out.next.off_since_ms == 0 && out.next.runout == RUNOUT_NONE && !out.next.restart_inhibit_active);
  // A glitch in MAINTAIN keeps MAINTAIN: a large error after the resume needs a fresh RECOVERY arm.
  in.supply_c = NAN;
  in.now_ms = 61000U;
  out = decide_demand(in, t, active(2));
  assert(out.next.regime_code == 2 && out.next.recovery_arm_ms == 0);
  in.supply_c = in.supply_target_c - (t.recovery_enter_c + 0.2f);
  in.now_ms = 62000U;
  out = decide_demand(in, t, out.next);
  assert(out.restart_reason == RESTART_INPUT_RECOVERED && out.next.regime_code == 2);
  assert(out.recovery_entry == RECOVERY_ENTRY_NONE && out.next.recovery_arm_ms == 62000U);
  assert(regime_after_invalid_input({0, RUNOUT_NONE}, 1) == 0);
  // The input stays invalid until after the compressor stopped at 300 s.
  in.supply_c = NAN;
  in.now_ms = 70000U;
  out = decide_demand(in, t, active(2));
  for (uint32_t now = 80000U; now <= 400000U; now += 10000U) {
    in.now_ms = now;
    in.compressor_active = now <= 300000U;
    out = decide_demand(in, t, out.next);
  }
  assert(out.next.off_since_ms == 300000U && out.next.runout == RUNOUT_NONE);
  in.supply_c = in.supply_target_c - 1.7f;
  in.room_c = 20.0f;
  in.now_ms = 410000U;
  out = decide_demand(in, t, out.next);
  assert(!out.next.heat_request_active && out.next.restart_inhibit_active);
  in.now_ms = 300000U + t.off_reentry_min_ms;
  out = decide_demand(in, t, out.next);
  assert(out.next.heat_request_active && out.restart_reason == RESTART_ROOM_DEMAND);
}
void test_stop_confirmation_and_rollover() {
  auto in = input();
  in.pid_output = 0.05f;
  in.supply_c = 36.0f;
  auto out = decide_demand(in, tuning(), active());
  assert(out.valid && out.next.heat_request_active && out.next.stop_arm_ms == 1000U);
  auto armed = out.next;
  in.now_ms = 360999U;
  assert(decide_demand(in, tuning(), armed).next.heat_request_active);
  in.now_ms = 361000U;
  out = decide_demand(in, tuning(), armed);
  assert(!out.next.heat_request_active && out.next.off_since_ms == 361000U && out.stop_reason == STOP_NORMAL);
  armed = active();
  armed.stop_arm_ms = UINT32_MAX - 1000U;
  in.now_ms = 358999U;
  assert(!decide_demand(in, tuning(), armed).next.heat_request_active);
  in.oil_return_mask_active = true;
  assert(decide_demand(in, tuning(), active()).next.stop_arm_ms == 0);
  in.oil_return_mask_active = false;
  in.pid_output = 0;
  in.supply_c = 35.3f;
  armed = active();
  armed.stop_arm_ms = 1000U;
  in.now_ms = 91000U;
  out = decide_demand(in, tuning(), armed);
  assert(!out.next.heat_request_active && out.stop_reason == STOP_LOW_LOAD);
}
void test_restart_lock_and_regimes() {
  assert(control_profile("Comfort").off_reentry_min_ms == 300000U);
  assert(control_profile("Balanced").off_reentry_min_ms == 480000U);
  assert(control_profile("Stable").off_reentry_min_ms == 600000U);
  auto in = input();
  DemandState off{false, 0, 1000U, false, false, 0};
  in.now_ms = 2000U;
  auto out = decide_demand(in, tuning(), off);
  assert(!out.next.heat_request_active && out.next.restart_inhibit_active);
  off.off_since_ms = UINT32_MAX - 1000U;
  in.now_ms = 1000U;
  out = decide_demand(in, tuning(), off);
  assert(!out.next.heat_request_active && out.next.restart_inhibit_active);
  off.off_since_ms = 0;
  out = decide_demand(in, tuning(), off);
  assert(out.next.heat_request_active && out.next.regime_code == 1 && out.demand >= 2);
  in.supply_c = 35.0f;
  in.room_data_fresh = true;
  in.room_c = 20.0f;
  out = decide_demand(in, tuning(), {});
  assert(out.next.heat_request_active && out.restart_reason == RESTART_ROOM_DEMAND);
  in.supply_c = 33.5f;
  in.room_c = 23.0f;
  out = decide_demand(in, tuning(), {});
  assert(!out.next.heat_request_active && out.next.restart_blocked_by_room);
  in = input();
  in.pid_output = 0.2f;
  in.applied_total_level = 7;
  out = decide_demand(in, tuning(), active(0));
  assert(out.next.regime_code == 1 && out.demand == 8 && near(out.demand_continuous, 8.0f));
  in.duo_running = true;
  in.applied_total_level = 18;
  out = decide_demand(in, tuning(), active(1));
  assert(out.next.regime_code == 1 && out.demand == 4 && near(out.demand_continuous, 4.0f));
  in.duo_running = false;
  in.supply_c = 34.85f;
  out = decide_demand(in, tuning(), active(1));
  assert(out.next.regime_code == 2 && out.demand == 3);
  in.supply_c = 34.0f;
  in.pid_output = 0.5f;
  // MAINTAIN -> RECOVERY waits for the confirm time (see test_recovery_entry_needs_persistent_error).
  out = decide_demand(in, tuning(), active(2));
  assert(out.next.regime_code == 2 && out.next.recovery_arm_ms == in.now_ms);
  auto armed = out.next;
  in.now_ms += tuning().recovery_confirm_ms;
  out = decide_demand(in, tuning(), armed);
  assert(out.next.regime_code == 1 && out.recovery_entry == RECOVERY_ENTRY_CONFIRMED);
  // Oil return and a warm room block a confirmed entry and drop the arm.
  in.oil_return_mask_active = true;
  out = decide_demand(in, tuning(), armed);
  assert(out.next.regime_code == 2 && out.next.recovery_arm_ms == 0U);
  in.supply_c = in.supply_target_c - (tuning().recovery_enter_c + tuning().recovery_bypass_extra_c);
  assert(decide_demand(in, tuning(), active(2)).next.regime_code == 2);
  in.supply_c = 34.0f;
  in.oil_return_mask_active = false;
  in.room_data_fresh = true;
  in.room_c = 21.0f;
  out = decide_demand(in, tuning(), armed);
  assert(out.next.regime_code == 2 && out.next.recovery_arm_ms == 0U);
}
// Duo at mild weather: one unit at level 1 sits just above the supply target while the room
// is below its setpoint. A zero PID output must not idle the dispatch (the unit would stop at
// the end of its minimum runtime without a confirmed stop and the peer would start at once).
void test_maintain_floor_keeps_running_while_room_wants_heat() {
  auto in = input();
  in.room_data_fresh = true;
  in.room_c = 20.0f;  // setpoint 20.5
  in.supply_c = in.supply_target_c + 0.6f;
  for (float pid : {0.0f, -0.4f}) {
    in.pid_output = pid;
    auto state = active(2);
    for (uint32_t t = 1000U; t <= 3601000U; t += 10000U) {
      in.now_ms = t;
      const auto out = decide_demand(in, tuning(), state);
      assert(out.valid && out.next.heat_request_active && out.demand == 1 && near(out.demand_continuous, 1.0f));
      // The runtime resets a negative PID integral while the floor holds (anti-windup).
      assert(maintain_floor_holds(out, pid, in.demand_max));
      state = out.next;
    }
  }
  // RECOVERY still follows the PID upwards.
  in.pid_output = 0.5f;
  in.supply_c = in.supply_target_c - 1.0f;
  const auto recovery = decide_demand(in, tuning(), active(1));
  assert(recovery.next.regime_code == 1 && recovery.demand_continuous >= 10.0f);
  assert(!maintain_floor_holds(recovery, in.pid_output, in.demand_max));
  // MAINTAIN with a PID request of at least one step is not held by the floor.
  in.supply_c = in.supply_target_c - 0.1f;
  in.pid_output = 0.05f;
  const auto requested = decide_demand(in, tuning(), active(2));
  assert(requested.next.regime_code == 2 && !maintain_floor_holds(requested, in.pid_output, in.demand_max));
  in.pid_output = 0.04f;
  assert(maintain_floor_holds(decide_demand(in, tuning(), active(2)), in.pid_output, in.demand_max));
  assert(!maintain_floor_holds(decide_demand(in, tuning(), active(2)), NAN, in.demand_max));
}
void test_hard_overshoot_stops_with_cold_room() {
  auto in = input();
  in.room_data_fresh = true;
  in.room_c = 19.0f;
  in.pid_output = 0.0f;
  in.supply_c = in.supply_target_c + 1.95f;
  auto out = decide_demand(in, tuning(), active(2));
  assert(out.next.heat_request_active && out.next.stop_arm_ms == 0);
  in.supply_c = in.supply_target_c + 2.0f;
  out = decide_demand(in, tuning(), active(2));
  assert(out.next.heat_request_active && out.next.stop_arm_ms == 1000U);
  // Far above target the stop confirms as fast as the low-load release.
  in.now_ms = 90999U;
  assert(decide_demand(in, tuning(), out.next).next.heat_request_active);
  in.now_ms = 91000U;
  out = decide_demand(in, tuning(), out.next);
  assert(!out.next.heat_request_active && out.stop_reason == STOP_HARD_OVERSHOOT && out.next.off_since_ms == 91000U);
  // A stop armed below the hard threshold confirms at once when the supply passes it.
  in.room_c = 21.0f;      // warm room: ordinary stop
  in.pid_output = 0.05f;  // one demand step: not a low-load release
  in.supply_c = in.supply_target_c + 1.0f;
  in.now_ms = 1000U;
  out = decide_demand(in, tuning(), active(2));
  assert(out.next.stop_arm_ms == 1000U);
  in.now_ms = 91000U;
  assert(decide_demand(in, tuning(), out.next).next.heat_request_active);
  in.supply_c = in.supply_target_c + 2.0f;
  assert(decide_demand(in, tuning(), out.next).stop_reason == STOP_HARD_OVERSHOOT);
  in.room_c = 19.0f;
  in.pid_output = 0.0f;
  // A stop band wider than 1.5 K keeps the hard stop 0.5 K above it.
  auto wide = tuning();
  wide.stop_delta_c = 1.8f;
  in.now_ms = 1000U;
  in.supply_c = in.supply_target_c + 2.25f;
  assert(decide_demand(in, wide, active(2)).next.stop_arm_ms == 0);
  in.supply_c = in.supply_target_c + 2.35f;
  assert(decide_demand(in, wide, active(2)).next.stop_arm_ms == 1000U);
}
// After a confirmed stop the supply sensor falls to the return temperature within a minute and
// the room is still below setpoint. Neither may restart heating before the off-time lock ends.
void test_off_lock_holds_restart_after_stop() {
  const auto t = tuning();
  auto in = input();
  in.room_data_fresh = true;
  in.room_c = 20.0f;
  in.pid_output = 0.8f;
  in.supply_c = in.supply_target_c - 1.7f;
  DemandState off{false, 0, 1000U, false, false, 0};
  for (uint32_t now = 1000U; now < 1000U + t.off_reentry_min_ms; now += 10000U) {
    in.now_ms = now;
    const auto out = decide_demand(in, t, off);
    assert(!out.next.heat_request_active && out.next.restart_inhibit_active && out.demand == 0 &&
           out.demand_continuous == 0.0f);
    off = out.next;
  }
  in.now_ms = 1000U + t.off_reentry_min_ms;
  const auto out = decide_demand(in, t, off);
  assert(out.next.heat_request_active && out.restart_reason == RESTART_ROOM_DEMAND);
}
// After a confirmed stop the unit runs on for its minimum runtime. The off-time lock counts from
// the compressor stop, so the peer unit cannot start right after the run-on ends.
void test_off_lock_counts_from_compressor_stop() {
  const auto t = tuning();
  auto in = input();
  in.room_data_fresh = true;
  in.room_c = 20.0f;
  in.pid_output = 0.8f;
  in.supply_c = in.supply_target_c - 1.7f;
  in.compressor_active = true;
  DemandState off{false, 0, 1000U, false, false, 0, 0, RUNOUT_AFTER_STOP};
  const uint32_t last_run_tick_ms = 291000U;  // the compressor stops 5 min after the stop decision
  for (uint32_t now = 1000U; now < last_run_tick_ms + t.off_reentry_min_ms; now += 10000U) {
    in.now_ms = now;
    in.compressor_active = now <= last_run_tick_ms;
    const auto out = decide_demand(in, t, off);
    assert(!out.next.heat_request_active && out.next.restart_inhibit_active);
    off = out.next;
  }
  assert(off.off_since_ms == last_run_tick_ms && off.runout == RUNOUT_NONE);
  in.now_ms = last_run_tick_ms + t.off_reentry_min_ms;
  const auto out = decide_demand(in, t, off);
  assert(out.next.heat_request_active && out.restart_reason == RESTART_ROOM_DEMAND);
  // Without a known stop (e.g. after a control reset) a running compressor does not slide the lock.
  in.compressor_active = true;
  in.now_ms = 5000000U;
  auto reset = decide_demand(in, t, DemandState{false, 0, 0, false, false, 0});
  assert(reset.next.heat_request_active && reset.restart_reason == RESTART_ROOM_DEMAND);
  in.room_c = 20.5f;
  in.supply_c = in.supply_target_c;
  reset = decide_demand(in, t, DemandState{false, 0, 0, false, false, 0});
  assert(!reset.next.heat_request_active && reset.next.off_since_ms == 5000000U);
  in.room_c = 20.0f;
  in.now_ms = 5000000U + t.off_reentry_min_ms;
  reset = decide_demand(in, t, reset.next);
  assert(reset.next.heat_request_active && reset.restart_reason == RESTART_ROOM_DEMAND);
}
// A confirmed stop with a running compressor marks the run-on; without one the lock starts at once.
void test_stop_marks_runout() {
  const auto t = tuning();
  auto in = input();
  in.pid_output = 0.05f;
  in.supply_c = 36.0f;
  in.compressor_active = true;
  auto out = decide_demand(in, t, active());
  in.now_ms = 1000U + t.off_confirm_ms;
  out = decide_demand(in, t, out.next);
  assert(!out.next.heat_request_active && out.next.runout == RUNOUT_AFTER_STOP);
  in.compressor_active = false;
  in.now_ms = 1000U;
  out = decide_demand(in, t, active());
  in.now_ms = 1000U + t.off_confirm_ms;
  out = decide_demand(in, t, out.next);
  assert(!out.next.heat_request_active && out.next.runout == RUNOUT_NONE);
}
// The low-load release stops at the room resume edge; room demand restarts only a gap below it,
// so one thermostat step cannot flip between stop and restart.
void test_room_restart_gap() {
  const auto t = tuning();  // setpoint 20.5, resume 0.05: release at 20.45, restart at 20.35
  assert(near(room_restart_edge_c(20.5f, t.room_resume_heat_c), 20.35f));
  auto in = input();
  in.room_data_fresh = true;
  in.room_c = 20.45f;
  in.pid_output = 0.0f;
  in.supply_c = in.supply_target_c + 0.3f;
  auto out = decide_demand(in, t, active(2));
  assert(out.next.stop_arm_ms == 1000U);
  in.now_ms = 91000U;
  out = decide_demand(in, t, out.next);
  assert(!out.next.heat_request_active && out.stop_reason == STOP_LOW_LOAD);
  in.supply_c = in.supply_target_c;  // above the restart band
  DemandState off{false, 0, 0, false, false, 0};
  for (float room : {20.45f, 20.4f, 20.36f}) {
    in.room_c = room;
    assert(!decide_demand(in, t, off).next.heat_request_active);
  }
  in.room_c = 20.35f;
  out = decide_demand(in, t, off);
  assert(out.next.heat_request_active && out.restart_reason == RESTART_ROOM_DEMAND);
}
// A fresh thermostat setpoint raise is a deliberate request and skips the off-time lock.
void test_setpoint_raise_skips_off_lock() {
  const auto t = tuning();
  auto in = input();
  in.room_data_fresh = true;
  in.room_c = 20.0f;
  in.room_setpoint_c = 20.5f;
  in.supply_c = in.supply_target_c - 0.2f;
  in.now_ms = 61000U;
  const DemandState off{false, 0, 1000U, false, false, 0};
  auto out = decide_demand(in, t, off);
  assert(!out.next.heat_request_active && out.next.restart_inhibit_active);
  in.setpoint_raise = true;
  out = decide_demand(in, t, off);
  assert(out.next.heat_request_active && out.restart_reason == RESTART_SETPOINT_RAISE);
  // The raise must still leave the room below the restart edge.
  in.room_c = 20.4f;
  out = decide_demand(in, t, off);
  assert(!out.next.heat_request_active && out.restart_reason == RESTART_NONE);
  // Stale room data never restarts on a raise.
  in.room_c = 20.0f;
  in.room_data_fresh = false;
  assert(!decide_demand(in, t, off).next.heat_request_active);
}
void test_maintain_caps() {
  struct Case {
    float error_c;
    int expected;
    bool duo_running = false;
  };
  const Case cases[] = {{-0.1f, 1},       {0.05f, 2},         {0.15f, 3},        {0.30f, 4},
                        {0.45f, 5},       {0.60f, 6},         {0.80f, 8},        {1.00f, 20},
                        {0.0f, 20, true}, {-0.04f, 20, true}, {-0.15f, 8, true}, {-1.05f, 1, true}};
  for (const auto& test : cases) {
    auto in = input();
    in.pid_output = 1.0f;
    in.supply_c = in.supply_target_c - test.error_c;
    in.oil_return_mask_active = true;
    in.duo_running = test.duo_running;
    const auto out = decide_demand(in, tuning(), active(2));
    assert(out.valid && out.next.regime_code == 2 && out.demand == test.expected &&
           near(out.demand_continuous, static_cast<float>(test.expected)));
  }
}
void test_outside_filter_target_and_cadence_rollover() {
  auto ema = update_outside_ema(1000U, 10.0f, 100.0f, {});
  assert(ema.next.initialized && near(ema.value_c, 10.0f));
  ema = update_outside_ema(11000U, 0.0f, 100.0f, ema.next);
  assert(near(ema.value_c, 9.090909f));
  OutsideEmaState rollover{10.0f, true, UINT32_MAX - 4999U};
  ema = update_outside_ema(5000U, 0.0f, 100.0f, rollover);
  assert(near(ema.value_c, 9.090909f));
  assert(!update_outside_ema(1000U, NAN, 100.0f, rollover).next.initialized);

  const std::array<CurvePoint, 6> points{{
      {-20.0f, 50.0f},
      {-10.0f, 45.0f},
      {0.0f, 40.0f},
      {5.0f, 37.5f},
      {10.0f, 35.0f},
      {15.0f, 30.0f},
  }};
  assert(near(supply_target(-5.0f, 40.0f, points, NAN, NAN, tuning(), 70.0f), 42.5f));
  assert(near(supply_target(-5.0f, 40.0f, points, 22.0f, 20.0f, tuning(), 70.0f), 40.5f));
  assert(near(supply_target(-5.0f, 40.0f, points, 22.0f, 20.0f, tuning(), 39.0f), 39.0f));
  assert(near(supply_target(NAN, 40.0f, points, NAN, NAN, tuning(), 70.0f), 40.0f));

  const auto modified = target_breakdown(-5.0f, 40.0f, points, 1.5f, 22.0f, 20.0f, tuning(), 70.0f);
  assert(near(modified.base_c, 42.5f) && near(modified.modifier_c, 1.5f));
  assert(near(modified.room_trim_c, 2.0f) && near(modified.selected_c, 42.0f));
  assert(near(target_breakdown(-5.0f, 40.0f, points, NAN, NAN, NAN, tuning(), 70.0f).modifier_c, 0.0f));
  assert(near(target_breakdown(-5.0f, 40.0f, points, 100.0f, NAN, NAN, tuning(), 70.0f).modifier_c, 5.0f));
  assert(near(target_breakdown(-5.0f, 40.0f, points, -100.0f, NAN, NAN, tuning(), 70.0f).modifier_c, -5.0f));
  assert(near(target_breakdown(-5.0f, 40.0f, points, 5.0f, NAN, NAN, tuning(), 40.0f).selected_c, 40.0f));
  const auto low_points = std::array<CurvePoint, 6>{
      {{-10.0f, 20.0f}, {-5.0f, 20.0f}, {0.0f, 20.0f}, {5.0f, 20.0f}, {10.0f, 20.0f}, {15.0f, 20.0f}}};
  assert(near(supply_target(0.0f, 20.0f, low_points, 22.0f, 20.0f, tuning(), 70.0f), 18.0f));
  assert(near(target_breakdown(0.0f, 20.0f, low_points, -5.0f, 22.0f, 20.0f, tuning(), 70.0f).selected_c, 18.0f));

  assert(cadence_due(100U, 0U, 30000U));
  assert(!cadence_due(1000U, UINT32_MAX - 1000U, 3000U));
  assert(cadence_due(2000U, UINT32_MAX - 1000U, 3000U));
  assert(elapsed_window_active(1000U, UINT32_MAX - 1000U, 3000U));
  assert(!elapsed_window_active(2000U, UINT32_MAX - 1000U, 3000U));
}
void test_recovery_entry_needs_persistent_error() {
  // Stable profile, one level just short of the target: the supply sags to 1.07 K below target.
  const auto stable = control_profile("Stable");
  auto in = input();
  in.pid_output = 1.0f;
  in.supply_c = in.supply_target_c - 1.07f;
  auto state = active(2);
  for (uint32_t t = 1000U; t < 1000U + stable.recovery_confirm_ms; t += 10000U) {
    in.now_ms = t;
    const auto out = decide_demand(in, stable, state);
    assert(out.next.regime_code == 2 && out.next.recovery_arm_ms == 1000U);
    state = out.next;
  }
  in.now_ms = 1000U + stable.recovery_confirm_ms;
  const auto entered = decide_demand(in, stable, state);
  assert(entered.next.regime_code == 1 && entered.next.recovery_arm_ms == 0U);

  // A brief dip resets the confirm timer.
  in.now_ms = 1000U;
  state = decide_demand(in, stable, active(2)).next;
  assert(state.recovery_arm_ms == 1000U);
  in.now_ms = 61000U;
  in.supply_c = in.supply_target_c - 0.6f;
  state = decide_demand(in, stable, state).next;
  assert(state.regime_code == 2 && state.recovery_arm_ms == 0U);
  in.now_ms = 121000U;
  in.supply_c = in.supply_target_c - 1.07f;
  state = decide_demand(in, stable, state).next;
  assert(state.regime_code == 2 && state.recovery_arm_ms == 121000U);

  // One sensor step below the threshold keeps the arm; two steps drop it.
  in.supply_c = in.supply_target_c - (stable.recovery_enter_c - kRecoveryArmHysteresisC);
  in.now_ms = 131000U;
  auto kept = decide_demand(in, stable, state);
  assert(kept.next.regime_code == 2 && kept.next.recovery_arm_ms == 121000U);
  // MAINTAIN caps stay off while armed (0.875 K would otherwise cap at 8).
  assert(kept.demand == in.demand_max);
  in.now_ms = 121000U + stable.recovery_confirm_ms;
  in.supply_c = in.supply_target_c - 1.07f;
  assert(decide_demand(in, stable, kept.next).next.regime_code == 1);
  in.now_ms = 141000U;
  in.supply_c = in.supply_target_c - (stable.recovery_enter_c - 2.0f * kRecoveryArmHysteresisC);
  const auto dropped = decide_demand(in, stable, kept.next);
  assert(dropped.next.regime_code == 2 && dropped.next.recovery_arm_ms == 0U && dropped.demand == 8);
  // Not armed: one step below the threshold does not arm.
  in.supply_c = in.supply_target_c - (stable.recovery_enter_c - kRecoveryArmHysteresisC);
  assert(decide_demand(in, stable, active(2)).next.recovery_arm_ms == 0U);

  // A large error still enters at once.
  in.supply_c = in.supply_target_c - (stable.recovery_enter_c + stable.recovery_bypass_extra_c);
  const auto bypass = decide_demand(in, stable, active(2));
  assert(bypass.next.regime_code == 1 && bypass.recovery_entry == RECOVERY_ENTRY_BYPASS);
  assert(decide_demand(in, stable, active(1)).recovery_entry == RECOVERY_ENTRY_NONE);

  // Room above setpoint + trim start never arms.
  in.supply_c = in.supply_target_c - 1.07f;
  in.room_data_fresh = true;
  in.room_c = in.room_setpoint_c + 1.0f;
  assert(decide_demand(in, stable, active(2)).next.recovery_arm_ms == 0U);

  // Timer survives millis() rollover.
  in.room_data_fresh = false;
  in.now_ms = UINT32_MAX - 1000U;
  state = decide_demand(in, stable, active(2)).next;
  in.now_ms = stable.recovery_confirm_ms - 1002U;
  assert(decide_demand(in, stable, state).next.regime_code == 2);
  in.now_ms = stable.recovery_confirm_ms;
  assert(decide_demand(in, stable, state).next.regime_code == 1);

  // A one-step PID dip keeps the arm; a larger dip drops it. Not armed, one step short does not arm.
  in.now_ms = 1000U;
  in.supply_c = in.supply_target_c - 1.07f;
  state = decide_demand(in, stable, active(2)).next;
  assert(state.recovery_arm_ms == 1000U);
  in.pid_output = static_cast<float>(kRecoveryArmDemandMin - kRecoveryArmDemandHysteresis) / in.demand_max;
  in.now_ms = 11000U;
  const auto pid_dip = decide_demand(in, stable, state);
  assert(pid_dip.demand == kRecoveryArmDemandMin - kRecoveryArmDemandHysteresis);
  assert(pid_dip.next.regime_code == 2 && pid_dip.next.recovery_arm_ms == 1000U);
  assert(decide_demand(in, stable, active(2)).next.recovery_arm_ms == 0U);
  in.pid_output = static_cast<float>(kRecoveryArmDemandMin - kRecoveryArmDemandHysteresis - 1) / in.demand_max;
  in.now_ms = 21000U;
  assert(decide_demand(in, stable, pid_dip.next).next.recovery_arm_ms == 0U);
  in.pid_output = 1.0f;

  // A start with a large error goes straight to RECOVERY and reports it; a small error starts in MAINTAIN.
  in.supply_c = in.supply_target_c - stable.recovery_enter_c;
  const auto started = decide_demand(in, stable, active(0));
  assert(started.next.regime_code == 1 && started.recovery_entry == RECOVERY_ENTRY_START);
  in.supply_c = in.supply_target_c - 0.5f;
  const auto started_low = decide_demand(in, stable, active(0));
  assert(started_low.next.regime_code == 2 && started_low.recovery_entry == RECOVERY_ENTRY_NONE);

  // Leaving the heat request clears the timer.
  in.now_ms = 1000U;
  state = decide_demand(in, stable, active(2)).next;
  state.heat_request_active = false;
  in.supply_c = in.supply_target_c + 0.5f;
  assert(decide_demand(in, stable, state).next.recovery_arm_ms == 0U);
}
}  // namespace
int main() {
  test_restart_matrix();
  test_reset_and_power_cap();
  test_capped_demand_rundown();
  test_oil_return_hold_and_rollover();
  test_invalid_inputs_fail_closed();
  test_invalid_input_starts_off_lock();
  test_invalid_input_runout();
  test_stop_confirmation_and_rollover();
  test_restart_lock_and_regimes();
  test_maintain_floor_keeps_running_while_room_wants_heat();
  test_hard_overshoot_stops_with_cold_room();
  test_off_lock_holds_restart_after_stop();
  test_off_lock_counts_from_compressor_stop();
  test_stop_marks_runout();
  test_room_restart_gap();
  test_setpoint_raise_skips_off_lock();
  test_maintain_caps();
  test_recovery_entry_needs_persistent_error();
  test_outside_filter_target_and_cadence_rollover();
  return 0;
}
