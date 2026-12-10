#pragma once

#include <algorithm>
#include <array>
#include <math.h>
#include <stdlib.h>
#include <stdint.h>
#include <string>

#include "oq_compressor_movement_logic.h"

namespace oq_curve {

inline constexpr int kMaintainOvershootDemandCap = 8;
// An armed RECOVERY entry stays armed while the error is within one supply sensor step of the
// threshold, so sensor flicker does not restart the confirm time.
inline constexpr float kRecoveryArmHysteresisC = 0.125f;
inline constexpr int kRecoveryArmDemandMin = 8;
inline constexpr int kRecoveryArmDemandHysteresis = 1;
// Supply overshoot above target that stops heating even while the room asks for heat.
inline constexpr float kMaintainHardOvershootC = 2.0f;
// Confirmation time for the low-load release and the hard overshoot stop.
inline constexpr uint32_t kFastStopConfirmMs = 90000UL;
// Extra room drop below the resume edge before room demand restarts heating. The low-load release
// stops at the resume edge, so without a gap one thermostat step would flip between stop and restart.
inline constexpr float kRoomRestartGapC = 0.10f;

struct ControlProfileTuning {
  float start_delta_c = 0.45f;
  float stop_delta_c = 0.90f;
  int off_pid_max_f = 1;
  uint32_t off_confirm_ms = 360000UL;
  float room_overheat_off_c = 0.30f;
  float room_resume_heat_c = 0.05f;
  float restart_delta_c = 0.80f;
  uint32_t off_reentry_min_ms = 480000UL;
  float recovery_enter_c = 0.75f;
  float recovery_exit_c = 0.25f;
  // MAINTAIN only switches to RECOVERY once the error has stayed above recovery_enter_c this long,
  // unless the error is at least recovery_enter_c + recovery_bypass_extra_c.
  uint32_t recovery_confirm_ms = 180000UL;
  float recovery_bypass_extra_c = 1.00f;
  float outside_tau_s = 1800.0f;
  float trim_start_c = 0.10f;
  float trim_gain = 1.50f;
  float trim_max_c = 2.00f;
  float quant_step_c = 0.5f;
  int steady_up_hold_s = 180;
  int steady_down_hold_s = 15;
  int recovery_up_hold_s = 45;
  int dual_startup_grace_s = 480;
  int dual_emergency_hold_min = 6;
  float dual_emergency_temp_err_c = 1.50f;
  float dual_disable_temp_err_max_c = 0.50f;
};

enum RestartReason : uint8_t {
  RESTART_NONE = 0,
  RESTART_WATER_BAND = 1,
  RESTART_ROOM_DEMAND = 2,
  RESTART_SETPOINT_RAISE = 3,
  RESTART_INPUT_RECOVERED = 4,
};

// What the off-time lock waits for after a stop while a compressor still runs on.
enum Runout : uint8_t {
  RUNOUT_NONE = 0,
  // A stop rule ended the heat request; the lock counts from the last compressor stop.
  RUNOUT_AFTER_STOP = 1,
  // Invalid input ended the heat request; if the input recovers before the compressor stops,
  // the request resumes without a compressor cycle.
  RUNOUT_AFTER_INPUT_STOP = 2,
};

struct RestartDecision {
  bool restart = false;
  bool blocked_by_room = false;
  bool blocked_by_off_lock = false;
  RestartReason reason = RESTART_NONE;
};

enum RecoveryEntry : uint8_t {
  RECOVERY_ENTRY_NONE = 0,
  RECOVERY_ENTRY_CONFIRMED = 1,
  RECOVERY_ENTRY_BYPASS = 2,
  RECOVERY_ENTRY_START = 3,
};

enum StopReason : uint8_t {
  STOP_NONE = 0,
  STOP_NORMAL = 1,
  STOP_LOW_LOAD = 2,
  STOP_HARD_OVERSHOOT = 3,
};
struct OilReturnDecision {
  uint32_t hold_until_ms = 0;
  bool mask_active = false;
};
struct DemandState {
  bool heat_request_active = false;
  uint32_t stop_arm_ms = 0;
  uint32_t off_since_ms = 0;
  bool restart_inhibit_active = false;
  bool restart_blocked_by_room = false;
  int regime_code = 0;
  uint32_t recovery_arm_ms = 0;
  uint8_t runout = RUNOUT_NONE;
};
struct DemandInput {
  uint32_t now_ms = 0;
  float pid_output = NAN, supply_target_c = NAN, supply_c = NAN;
  float room_c = NAN, room_setpoint_c = NAN;
  bool room_data_fresh = false;
  bool oil_return_mask_active = false;
  int applied_total_level = 0;
  int demand_max = 0;
  bool duo_running = false;
  // A fresh thermostat setpoint raise (heat intent) while no compressor runs.
  bool setpoint_raise = false;
  // A unit has an applied level > 0 for the curve, e.g. its minimum runtime after a stop.
  bool compressor_active = false;
};
struct DemandDecision {
  DemandState next;
  float demand_continuous = NAN;
  int demand = 0, demand_pre_guardrail = 0;
  bool valid = false;
  StopReason stop_reason = STOP_NONE;
  RestartReason restart_reason = RESTART_NONE;
  RecoveryEntry recovery_entry = RECOVERY_ENTRY_NONE;
};

struct DispatchCandidate {
  bool valid = false;
  int hp1_level = 0;
  int hp2_level = 0;
  float power_w = 0.0f;
  float error_w = 1.0e9f;
  int active_hp_count = 0;
  int balance_gap = 0;
  int modulation_hz = -1;
};

struct OutsideEmaState {
  float value_c = NAN;
  bool initialized = false;
  uint32_t last_ms = 0;
};

struct OutsideEmaDecision {
  OutsideEmaState next;
  float value_c = NAN;
};

struct CurvePoint {
  float outside_c = NAN;
  float target_c = NAN;
};

struct TargetBreakdown {
  float base_c = NAN;
  float modifier_c = 0.0f;
  float room_trim_c = 0.0f;
  float selected_c = NAN;
};

inline ControlProfileTuning control_profile(const std::string& profile_option) {
  ControlProfileTuning tuning;
  if (profile_option == "Comfort") {
    tuning.start_delta_c = 0.30f;
    tuning.stop_delta_c = 0.70f;
    tuning.off_confirm_ms = 240000UL;
    tuning.room_overheat_off_c = 0.20f;
    tuning.room_resume_heat_c = 0.03f;
    tuning.restart_delta_c = 0.60f;
    tuning.off_reentry_min_ms = 300000UL;
    tuning.recovery_enter_c = 0.55f;
    tuning.recovery_exit_c = 0.15f;
    tuning.recovery_confirm_ms = 90000UL;
    tuning.recovery_bypass_extra_c = 0.75f;
    tuning.outside_tau_s = 900.0f;
    tuning.trim_start_c = 0.05f;
    tuning.trim_gain = 2.00f;
    tuning.quant_step_c = 0.25f;
    tuning.steady_up_hold_s = 90;
    tuning.steady_down_hold_s = 10;
    tuning.recovery_up_hold_s = 30;
    tuning.dual_startup_grace_s = 300;
    tuning.dual_emergency_hold_min = 4;
    tuning.dual_emergency_temp_err_c = 1.20f;
    tuning.dual_disable_temp_err_max_c = 0.70f;
  } else if (profile_option == "Stable") {
    tuning.start_delta_c = 0.65f;
    tuning.stop_delta_c = 1.10f;
    tuning.off_confirm_ms = 420000UL;
    tuning.room_overheat_off_c = 0.35f;
    tuning.room_resume_heat_c = 0.08f;
    tuning.restart_delta_c = 1.00f;
    tuning.off_reentry_min_ms = 600000UL;
    tuning.recovery_enter_c = 1.00f;
    tuning.recovery_exit_c = 0.35f;
    tuning.recovery_confirm_ms = 300000UL;
    tuning.recovery_bypass_extra_c = 1.25f;
    tuning.outside_tau_s = 3600.0f;
    tuning.trim_start_c = 0.15f;
    tuning.trim_gain = 1.00f;
    tuning.trim_max_c = 2.50f;
    tuning.quant_step_c = 1.0f;
    tuning.steady_up_hold_s = 300;
    tuning.steady_down_hold_s = 30;
    tuning.recovery_up_hold_s = 75;
    tuning.dual_startup_grace_s = 600;
    tuning.dual_emergency_hold_min = 8;
    tuning.dual_emergency_temp_err_c = 1.80f;
    tuning.dual_disable_temp_err_max_c = 0.40f;
  }

  return tuning;
}

inline float room_restart_edge_c(float room_sp_c, float room_resume_heat_c) {
  return room_sp_c - room_resume_heat_c - kRoomRestartGapC;
}

// Supply overshoot above target that stops heating regardless of the room.
inline float hard_overshoot_delta_c(float stop_delta_c) {
  return std::max(kMaintainHardOvershootC, stop_delta_c + 0.5f);
}

// The off-time lock holds every restart except a fresh setpoint raise. Right after a stop the supply
// sensor reads return water within a minute, so a supply undershoot or a room below setpoint is no
// reason to restart early.
inline RestartDecision evaluate_restart(bool below_restart_band, bool off_lock_active, bool room_data_fresh,
                                        float room_c, float room_sp_c, float room_overheat_off_c,
                                        float room_resume_heat_c, bool setpoint_raise = false) {
  RestartDecision decision;
  const bool room_values_valid = room_data_fresh && isfinite(room_c) && isfinite(room_sp_c);
  const bool room_requests_heat = room_values_valid && room_c <= room_restart_edge_c(room_sp_c, room_resume_heat_c);
  if (room_requests_heat) {
    if (setpoint_raise) {
      decision.restart = true;
      decision.reason = RESTART_SETPOINT_RAISE;
      return decision;
    }
    if (off_lock_active) {
      decision.blocked_by_off_lock = true;
      return decision;
    }
    decision.restart = true;
    decision.reason = RESTART_ROOM_DEMAND;
    return decision;
  }

  if (!below_restart_band) return decision;

  const bool room_blocks_water_restart = room_values_valid && room_c >= (room_sp_c + room_overheat_off_c);
  if (room_blocks_water_restart) {
    decision.blocked_by_room = true;
    return decision;
  }

  if (off_lock_active) {
    decision.blocked_by_off_lock = true;
    return decision;
  }

  decision.restart = true;
  decision.reason = RESTART_WATER_BAND;
  return decision;
}

inline uint32_t timestamp_ms(uint32_t now_ms) { return now_ms == 0 ? UINT32_MAX : now_ms; }

inline OilReturnDecision update_oil_return_hold(uint32_t now_ms, bool oil_return_active, uint32_t hold_until_ms,
                                                uint32_t hold_ms) {
  if (oil_return_active) {
    uint32_t deadline_ms = now_ms + hold_ms;
    if (deadline_ms == 0) deadline_ms = 1;
    return {deadline_ms, true};
  }
  if (hold_until_ms != 0 && static_cast<int32_t>(hold_until_ms - now_ms) > 0) return {hold_until_ms, true};
  return {};
}

inline OutsideEmaDecision update_outside_ema(uint32_t now_ms, float outside_c, float tau_s,
                                             const OutsideEmaState& state) {
  OutsideEmaDecision out;
  if (!isfinite(outside_c)) return out;
  if (!state.initialized || state.last_ms == 0 || !isfinite(state.value_c) || !isfinite(tau_s) || tau_s <= 0.0f) {
    out.next = {outside_c, true, timestamp_ms(now_ms)};
    out.value_c = outside_c;
    return out;
  }
  const float dt_s = static_cast<float>(static_cast<uint32_t>(now_ms - state.last_ms)) / 1000.0f;
  const float alpha = std::max(0.0f, std::min(1.0f, dt_s / (tau_s + dt_s)));
  out.value_c = state.value_c + alpha * (outside_c - state.value_c);
  out.next = {out.value_c, true, timestamp_ms(now_ms)};
  return out;
}

inline TargetBreakdown target_breakdown(float outside_c, float fallback_c, const std::array<CurvePoint, 6>& points,
                                        float modifier_c, float room_c, float room_setpoint_c,
                                        const ControlProfileTuning& tuning, float max_water_c) {
  TargetBreakdown result;
  result.base_c = fallback_c;
  if (isfinite(outside_c)) {
    if (outside_c <= points.front().outside_c)
      result.base_c = points.front().target_c;
    else if (outside_c >= points.back().outside_c)
      result.base_c = points.back().target_c;
    else
      for (size_t i = 0; i + 1 < points.size(); ++i)
        if (outside_c >= points[i].outside_c && outside_c <= points[i + 1].outside_c) {
          const float fraction = (outside_c - points[i].outside_c) / (points[i + 1].outside_c - points[i].outside_c);
          result.base_c = points[i].target_c + fraction * (points[i + 1].target_c - points[i].target_c);
          break;
        }
  }
  result.modifier_c = isfinite(modifier_c) ? std::max(-5.0f, std::min(5.0f, modifier_c)) : 0.0f;
  float target_c = result.base_c + result.modifier_c;
  if (result.modifier_c != 0.0f && isfinite(target_c)) target_c = fmaxf(target_c, 20.0f);
  if (isfinite(target_c) && isfinite(room_c) && isfinite(room_setpoint_c)) {
    const float warm_error_c = room_c - room_setpoint_c;
    if (warm_error_c > tuning.trim_start_c) {
      result.room_trim_c =
          std::max(0.0f, std::min(tuning.trim_max_c, (warm_error_c - tuning.trim_start_c) * tuning.trim_gain));
      target_c -= result.room_trim_c;
    }
  }
  if (isfinite(target_c) && tuning.quant_step_c > 0.0f)
    target_c = roundf(target_c / tuning.quant_step_c) * tuning.quant_step_c;
  if (isfinite(target_c) && isfinite(max_water_c)) target_c = fminf(target_c, max_water_c);
  result.selected_c = target_c;
  return result;
}

inline float supply_target(float outside_c, float fallback_c, const std::array<CurvePoint, 6>& points, float room_c,
                           float room_setpoint_c, const ControlProfileTuning& tuning, float max_water_c) {
  return target_breakdown(outside_c, fallback_c, points, 0.0f, room_c, room_setpoint_c, tuning, max_water_c).selected_c;
}

inline bool cadence_due(uint32_t now_ms, uint32_t last_ms, uint32_t target_ms) {
  return target_ms > 0 && (last_ms == 0 || static_cast<uint32_t>(now_ms - last_ms) >= target_ms);
}

inline bool elapsed_window_active(uint32_t now_ms, uint32_t started_ms, uint32_t duration_ms) {
  return started_ms != 0 && duration_ms > 0 && static_cast<uint32_t>(now_ms - started_ms) < duration_ms;
}

struct OffLockState {
  uint32_t off_since_ms = 0;
  uint8_t runout = RUNOUT_NONE;
};

// After a stop a unit runs on until its minimum runtime ends, so the off-time lock counts from the
// last compressor stop, not from the stop decision. Only a known stop slides the lock; after a
// control reset a running compressor does not extend it.
inline OffLockState track_runout(OffLockState state, bool compressor_active, uint32_t now_ms) {
  if (state.runout == RUNOUT_NONE) return state;
  if (compressor_active) {
    state.off_since_ms = timestamp_ms(now_ms);
  } else {
    state.runout = RUNOUT_NONE;
  }
  return state;
}

// Invalid input stops heating without a stop rule. The off-time lock still starts at that stop, so a
// glitch cannot hand the heat over to the peer unit right after it.
inline OffLockState off_lock_after_invalid_input(bool heat_request_active, OffLockState state, bool compressor_active,
                                                 uint32_t now_ms) {
  if (heat_request_active) {
    state.off_since_ms = timestamp_ms(now_ms);
    state.runout = compressor_active ? RUNOUT_AFTER_INPUT_STOP : RUNOUT_NONE;
    return state;
  }
  return track_runout(state, compressor_active, now_ms);
}

// While the compressor runs through an invalid-input stop, the regime is kept so a resume continues
// where it was. The RECOVERY arm restarts: the error was not measured during the glitch.
inline int regime_after_invalid_input(const OffLockState& lock, int regime_code) {
  return lock.runout == RUNOUT_AFTER_INPUT_STOP ? regime_code : 0;
}

inline DemandDecision decide_demand(const DemandInput& in, const ControlProfileTuning& requested_tuning,
                                    const DemandState& state) {
  DemandDecision out;
  const float tuning_values[] = {requested_tuning.start_delta_c,       requested_tuning.stop_delta_c,
                                 requested_tuning.room_overheat_off_c, requested_tuning.room_resume_heat_c,
                                 requested_tuning.restart_delta_c,     requested_tuning.recovery_enter_c,
                                 requested_tuning.recovery_exit_c,     requested_tuning.trim_start_c};
  bool tuning_valid = true;
  for (float value : tuning_values) tuning_valid = tuning_valid && isfinite(value);
  tuning_valid = tuning_valid && isfinite(requested_tuning.recovery_bypass_extra_c);
  if (in.demand_max <= 0 || !isfinite(in.pid_output) || !isfinite(in.supply_target_c) || !isfinite(in.supply_c) ||
      !tuning_valid) {
    const auto lock = off_lock_after_invalid_input(state.heat_request_active, {state.off_since_ms, state.runout},
                                                   in.compressor_active, in.now_ms);
    out.next.off_since_ms = lock.off_since_ms;
    out.next.runout = lock.runout;
    out.next.regime_code = regime_after_invalid_input(lock, state.regime_code);
    return out;
  }

  ControlProfileTuning tuning = requested_tuning;
  tuning.stop_delta_c = std::max(tuning.stop_delta_c, tuning.start_delta_c + 0.10f);
  tuning.restart_delta_c = std::max(tuning.restart_delta_c, tuning.start_delta_c + 0.05f);
  tuning.off_pid_max_f = std::max(0, std::min(in.demand_max, tuning.off_pid_max_f));

  float demand_continuous = in.pid_output <= 0.0f   ? 0.0f
                            : in.pid_output >= 1.0f ? static_cast<float>(in.demand_max)
                                                    : in.pid_output * static_cast<float>(in.demand_max);
  int demand = std::max(0, std::min(in.demand_max, static_cast<int>(lroundf(demand_continuous))));
  out.demand_pre_guardrail = demand;
  out.next = state;
  out.next.restart_inhibit_active = out.next.restart_blocked_by_room = false;

  const bool room_valid = in.room_data_fresh && isfinite(in.room_c) && isfinite(in.room_setpoint_c);
  const bool room_warm_for_off = room_valid && in.room_c >= in.room_setpoint_c + tuning.room_overheat_off_c;
  // MAINTAIN keeps a running unit at its floor while the room still wants heat (see the demand
  // floor below), so a cold room cannot hold the stop forever: far above target it stops anyway.
  const bool hard_overshoot = in.supply_c >= in.supply_target_c + hard_overshoot_delta_c(tuning.stop_delta_c);
  const bool room_allows_off = !room_valid || room_warm_for_off || hard_overshoot;
  const bool normal_stop = !in.oil_return_mask_active && in.supply_c >= in.supply_target_c + tuning.stop_delta_c &&
                           demand <= tuning.off_pid_max_f && room_allows_off;
  const bool low_load_stop = !in.oil_return_mask_active && state.heat_request_active && state.regime_code == 2 &&
                             out.demand_pre_guardrail <= 0 &&
                             (!room_valid || in.room_c >= in.room_setpoint_c - tuning.room_resume_heat_c) &&
                             in.supply_c >= in.supply_target_c + 0.25f;

  if (out.next.heat_request_active) {
    if (normal_stop || low_load_stop) {
      // Far above target the unit only runs at its floor, so confirm the stop quickly.
      const bool hard_stop = normal_stop && hard_overshoot && !low_load_stop;
      const uint32_t confirm_ms = low_load_stop || hard_stop
                                      ? std::min<uint32_t>(tuning.off_confirm_ms, kFastStopConfirmMs)
                                      : tuning.off_confirm_ms;
      if (out.next.stop_arm_ms == 0) {
        out.next.stop_arm_ms = timestamp_ms(in.now_ms);
      } else if (static_cast<uint32_t>(in.now_ms - out.next.stop_arm_ms) >= confirm_ms) {
        out.next.heat_request_active = false;
        out.next.stop_arm_ms = 0;
        out.next.off_since_ms = timestamp_ms(in.now_ms);
        out.next.runout = in.compressor_active ? RUNOUT_AFTER_STOP : RUNOUT_NONE;
        out.stop_reason = low_load_stop ? STOP_LOW_LOAD : hard_stop ? STOP_HARD_OVERSHOOT : STOP_NORMAL;
      }
    } else {
      out.next.stop_arm_ms = 0;
    }
  } else {
    out.next.stop_arm_ms = 0;
    const auto lock = track_runout({out.next.off_since_ms, out.next.runout}, in.compressor_active, in.now_ms);
    out.next.off_since_ms = lock.off_since_ms;
    out.next.runout = lock.runout;
    const bool off_age_known = out.next.off_since_ms != 0;
    if (!off_age_known) out.next.off_since_ms = timestamp_ms(in.now_ms);
    const bool below_restart_band = in.supply_c <= in.supply_target_c - tuning.restart_delta_c;
    const bool off_lock_active = off_age_known && tuning.off_reentry_min_ms > 0 &&
                                 static_cast<uint32_t>(in.now_ms - out.next.off_since_ms) < tuning.off_reentry_min_ms;
    const auto restart =
        evaluate_restart(below_restart_band, off_lock_active, room_valid, in.room_c, in.room_setpoint_c,
                         tuning.room_overheat_off_c, tuning.room_resume_heat_c, in.setpoint_raise);
    out.next.restart_inhibit_active = restart.blocked_by_off_lock;
    out.next.restart_blocked_by_room = restart.blocked_by_room;
    out.restart_reason = restart.reason;
    if (restart.restart) out.next.heat_request_active = true;
    if (out.next.runout == RUNOUT_AFTER_INPUT_STOP) {
      // The input recovered while the compressor still runs: no compressor cycle happened.
      out.next.restart_inhibit_active = false;
      out.next.restart_blocked_by_room = false;
      out.restart_reason = RESTART_INPUT_RECOVERED;
      out.next.heat_request_active = true;
    }
    if (out.next.heat_request_active) {
      out.next.off_since_ms = 0;
      out.next.runout = RUNOUT_NONE;
    }
  }

  if (!out.next.heat_request_active) {
    demand = 0;
    out.next.regime_code = 0;
    out.next.recovery_arm_ms = 0;
  } else {
    out.next.restart_inhibit_active = false;
    out.next.restart_blocked_by_room = false;
    out.next.off_since_ms = 0;
    demand = std::max(1, demand);
    const float supply_error_c = in.supply_target_c - in.supply_c;
    int regime = out.next.regime_code;
    if (regime != 1 && regime != 2) {
      regime = supply_error_c >= tuning.recovery_enter_c ? 1 : 2;
      if (regime == 1) out.recovery_entry = RECOVERY_ENTRY_START;
    }
    // A single level that cannot quite hold the target lets the supply sag just past recovery_enter_c.
    // Entering RECOVERY on that brief dip ramps fast, overshoots and drops back to the lowest level,
    // which loops every few minutes. Require the error to persist unless it is clearly large.
    const bool armed = out.next.recovery_arm_ms != 0;
    const float arm_threshold_c = tuning.recovery_enter_c - (armed ? kRecoveryArmHysteresisC : 0.0f);
    const int arm_demand_min = kRecoveryArmDemandMin - (armed ? kRecoveryArmDemandHysteresis : 0);
    const bool recovery_wanted = regime == 2 && !in.oil_return_mask_active && supply_error_c >= arm_threshold_c &&
                                 demand >= arm_demand_min &&
                                 (!room_valid || in.room_c <= in.room_setpoint_c + tuning.trim_start_c);
    if (regime == 1 && supply_error_c <= tuning.recovery_exit_c) {
      regime = 2;
    } else if (recovery_wanted) {
      const bool deep_error = supply_error_c >= tuning.recovery_enter_c + tuning.recovery_bypass_extra_c;
      if (!armed) out.next.recovery_arm_ms = timestamp_ms(in.now_ms);
      if (deep_error) {
        regime = 1;
        out.recovery_entry = RECOVERY_ENTRY_BYPASS;
      } else if (static_cast<uint32_t>(in.now_ms - out.next.recovery_arm_ms) >= tuning.recovery_confirm_ms) {
        regime = 1;
        out.recovery_entry = RECOVERY_ENTRY_CONFIRMED;
      }
    }
    if (!recovery_wanted || regime != 2) out.next.recovery_arm_ms = 0;
    out.next.regime_code = regime;
    if (regime == 1) {
      // The single ramp floor would feed applied Duo power back into its PID request.
      if (!in.duo_running) demand = std::max(demand, std::min(in.demand_max, std::max(2, in.applied_total_level + 1)));
    } else if (out.next.recovery_arm_ms == 0) {
      // While a RECOVERY entry is being confirmed the caps stay off, as they were when entry was immediate.
      static constexpr float thresholds[] = {0.00f, 0.10f, 0.20f, 0.35f, 0.50f, 0.70f, 0.90f};
      static constexpr int caps[] = {1, 2, 3, 4, 5, 6, kMaintainOvershootDemandCap};
      // Let PID sustain an active Duo through small crossings of the setpoint.
      // Apply the shifted caps on overshoot; low PID demand can still shed Duo.
      constexpr float duo_overshoot_band_c = 0.10f;
      const float cap_error_c = in.duo_running ? supply_error_c + thresholds[6] + duo_overshoot_band_c : supply_error_c;
      for (int i = 0; i < 7; ++i)
        if (cap_error_c <= thresholds[i]) {
          demand = std::min(demand, caps[i]);
          break;
        }
    }
  }

  // While the heat request stays active, MAINTAIN keeps at least the lowest demand step. A PID
  // output at zero would otherwise idle the dispatch; the unit then stops when its minimum runtime
  // ends without a confirmed stop, so the off-time lock never starts and heat returns at once,
  // on the peer unit in a Duo. Stops go through the stop rules above instead.
  out.demand_continuous = !out.next.heat_request_active ? 0.0f
                          : out.next.regime_code == 1
                              ? std::max(demand_continuous, static_cast<float>(demand))
                              : std::min(std::max(demand_continuous, 1.0f), static_cast<float>(demand));
  out.demand = demand;
  out.valid = true;
  return out;
}

// A running single unit holds its level from target until it is kNearTargetHoldBandC above it.
// Up to kNearTargetShedBandC above target it sheds at most one level per kNearTargetShedHoldMs, so the
// supply can show the effect of a step before the next one; further above, the profile down hold
// applies. More than kNearTargetClimbErrorC below target it asks one level more; the profile up hold
// paces that climb.
inline constexpr float kNearTargetHoldBandC = 0.2f;
inline constexpr float kNearTargetShedBandC = 0.5f;
inline constexpr float kNearTargetClimbErrorC = 0.3f;
inline constexpr uint32_t kNearTargetShedHoldMs = 90000UL;

struct NearTargetHoldInput {
  int requested_level = 0;           // level the dispatch picked for the running unit
  int applied_level = 0;             // level that unit runs at now
  bool applied_level_valid = false;  // the applied level is still allowed and has a power model
  bool next_level_valid = false;     // one level above the applied level is allowed and has a power model
  float supply_error_c = NAN;        // target minus supply
  bool power_limited = false;        // the supervisory power limiter caps demand
  bool fixed_level = false;
  bool defrost = false;  // no climb while a defrost pulls the supply down
  bool allowed = false;  // near_target_hold_allowed()
  uint32_t since_level_change_ms = UINT32_MAX;
};

// Time since a change stamped at last_change_ms; a zero stamp means no change since boot.
inline uint32_t since_change_ms(uint32_t now_ms, uint32_t last_change_ms) {
  return last_change_ms == 0 ? UINT32_MAX : static_cast<uint32_t>(now_ms - last_change_ms);
}

// RECOVERY ramps on its own rules, so the hold only acts in MAINTAIN. With a lagging supply sensor
// RECOVERY climbs past the level that holds the target; holding that level after RECOVERY until the
// sensor shows the overshoot ran into the hard-overshoot stop. After RECOVERY the hold therefore waits
// until the unit has shed back to one level above where RECOVERY began. A RECOVERY that starts
// before that shed takes its own entry level: after a deep start a unit that needs a high level
// never sheds back to the first entry level, and keeping it would switch the hold off for good.
struct NearTargetRecoveryState {
  int last_regime_code = 0;
  int entry_level = 0;   // applied level when RECOVERY began
  int shed_ceiling = 0;  // 0: no shed pending
};

inline bool near_target_hold_allowed(NearTargetRecoveryState& state, int regime_code, int applied_level) {
  if (regime_code == 1 && state.last_regime_code != 1) state.entry_level = applied_level;
  if (regime_code != 1 && state.last_regime_code == 1) state.shed_ceiling = state.entry_level + 1;
  state.last_regime_code = regime_code;
  if (state.shed_ceiling > 0 && applied_level <= state.shed_ceiling) state.shed_ceiling = 0;
  return regime_code == 2 && state.shed_ceiling == 0;
}

// The MAINTAIN caps shed demand near target as if the house load were small there. When one level
// cannot hold the target, that sheds below target, the supply sags into RECOVERY and the level saws
// up and down. Holding the level stops that saw; the slow climb keeps a held level from settling far
// below target. Shedding faster than the supply responds overshoots the shed, so near target it is slow.
inline int hold_level_near_target(const NearTargetHoldInput& in) {
  if (!in.allowed || in.requested_level <= 0 || in.applied_level <= 0 || !in.applied_level_valid || in.fixed_level ||
      in.power_limited || !isfinite(in.supply_error_c))
    return in.requested_level;
  if (in.requested_level < in.applied_level) {
    const bool hold = in.supply_error_c > -kNearTargetHoldBandC ||
                      (in.supply_error_c > -kNearTargetShedBandC && in.since_level_change_ms < kNearTargetShedHoldMs);
    if (!hold) return in.requested_level;
  }
  const bool climb = in.requested_level <= in.applied_level && in.supply_error_c > kNearTargetClimbErrorC &&
                     in.next_level_valid && !in.defrost;
  return climb ? in.applied_level + 1 : std::max(in.requested_level, in.applied_level);
}

// True while the MAINTAIN floor keeps the request above what the PID asks for.
inline bool maintain_floor_holds(const DemandDecision& decision, float pid_output, int demand_max) {
  return decision.valid && decision.next.heat_request_active && decision.next.regime_code == 2 && demand_max > 0 &&
         isfinite(pid_output) && pid_output * static_cast<float>(demand_max) < 1.0f;
}

inline void reset_control_state(float& demand_continuous, int& demand_curve, int& demand_pre_guardrail,
                                bool& heat_request_active, uint32_t& stop_arm_ms, uint32_t& off_since_ms,
                                bool& restart_inhibit_active, bool& restart_blocked_by_room, int& regime_code,
                                uint32_t& recovery_arm_ms) {
  demand_continuous = NAN;
  demand_curve = 0;
  demand_pre_guardrail = 0;
  heat_request_active = false;
  stop_arm_ms = 0;
  off_since_ms = 0;
  restart_inhibit_active = false;
  restart_blocked_by_room = false;
  regime_code = 0;
  recovery_arm_ms = 0;
}

inline void reset_outside_ema_state(float& outside_ema_c, bool& outside_ema_initialized,
                                    uint32_t& outside_ema_last_ms) {
  outside_ema_c = 0.0f;
  outside_ema_initialized = false;
  outside_ema_last_ms = 0;
}

inline void reset_request_state(uint32_t& request_last_loop_ms, int& request_total_level, int& request_owner_hp,
                                int& dispatch_hp1_level, int& dispatch_hp2_level, int& capacity_mode_code) {
  request_last_loop_ms = 0;
  request_total_level = 0;
  request_owner_hp = 0;
  dispatch_hp1_level = 0;
  dispatch_hp2_level = 0;
  capacity_mode_code = 0;
}

inline DispatchCandidate invalid_dispatch_candidate() { return DispatchCandidate{}; }

inline float power_capped_demand_u(float demand, int cap_f, int max_f) {
  if (max_f <= 0 || cap_f <= 0 || !isfinite(demand)) return 0.0f;  // Invalid continuous demand fails closed.
  return std::max(0.0f, std::min({demand, (float)cap_f, (float)max_f})) / (float)max_f;
}

inline bool update_demand_rundown(int capped, int& previous_capped) {
  const bool decreasing = capped < previous_capped;
  previous_capped = capped;
  return decreasing;
}

inline float phase_target_power_w(bool heat_phase, float capped_demand_u, float single_cap_w, float duo_cap_w) {
  if (!isfinite(capped_demand_u) || capped_demand_u <= 0.0f) return 0.0f;
  const float single_target_w = isfinite(single_cap_w) ? (single_cap_w * capped_demand_u) : 0.0f;
  const float duo_target_w = isfinite(duo_cap_w) ? (duo_cap_w * capped_demand_u) : single_target_w;
  return heat_phase ? single_target_w : duo_target_w;
}

inline int pick_single_owner(bool demand_active, int stored_owner_hp, bool prev_hp1_on, bool prev_hp2_on,
                             bool lead_is_hp1) {
  if (!demand_active) return 0;
  if (prev_hp1_on != prev_hp2_on) return prev_hp1_on ? 1 : 2;
  if (stored_owner_hp == 1 || stored_owner_hp == 2) return stored_owner_hp;
  return lead_is_hp1 ? 1 : 2;
}

inline bool better_dispatch_candidate(const DispatchCandidate& candidate, const DispatchCandidate& best,
                                      int prev_hp1_level, int prev_hp2_level, bool use_frequency_movement = false) {
  if (!candidate.valid) return false;
  if (!best.valid) return true;
  if (fabsf(candidate.error_w - best.error_w) > 50.0f) return candidate.error_w < best.error_w;

  const int candidate_starts = ((prev_hp1_level == 0) && (candidate.hp1_level > 0) ? 1 : 0) +
                               ((prev_hp2_level == 0) && (candidate.hp2_level > 0) ? 1 : 0);
  const int best_starts =
      ((prev_hp1_level == 0) && (best.hp1_level > 0) ? 1 : 0) + ((prev_hp2_level == 0) && (best.hp2_level > 0) ? 1 : 0);
  if (candidate_starts != best_starts) return candidate_starts < best_starts;

  if (!use_frequency_movement) {
    const int candidate_moves = abs(candidate.hp1_level - prev_hp1_level) + abs(candidate.hp2_level - prev_hp2_level);
    const int best_moves = abs(best.hp1_level - prev_hp1_level) + abs(best.hp2_level - prev_hp2_level);
    if (candidate_moves != best_moves) return candidate_moves < best_moves;
  } else {
    const int candidate_stops = ((prev_hp1_level > 0) && (candidate.hp1_level == 0) ? 1 : 0) +
                                ((prev_hp2_level > 0) && (candidate.hp2_level == 0) ? 1 : 0);
    const int best_stops = ((prev_hp1_level > 0) && (best.hp1_level == 0) ? 1 : 0) +
                           ((prev_hp2_level > 0) && (best.hp2_level == 0) ? 1 : 0);
    if (candidate_stops != best_stops) return candidate_stops < best_stops;
    if (candidate.modulation_hz >= 0 && best.modulation_hz >= 0 && candidate.modulation_hz != best.modulation_hz)
      return candidate.modulation_hz < best.modulation_hz;
  }

  if (candidate.active_hp_count != best.active_hp_count) {
    return candidate.active_hp_count < best.active_hp_count;
  }
  if (candidate.balance_gap != best.balance_gap) return candidate.balance_gap < best.balance_gap;
  return candidate.power_w < best.power_w;
}

inline const char* regime_name(int regime_code) {
  switch (regime_code) {
    case 1:
      return "recovery";
    case 2:
      return "maintain";
    default:
      return "off";
  }
}

inline const char* capacity_mode_name(int capacity_mode_code) {
  switch (capacity_mode_code) {
    case 1:
      return "single";
    case 2:
      return "duo";
    default:
      return "off";
  }
}

}  // namespace oq_curve
