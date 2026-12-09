import unittest
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
YAML = (ROOT / "openquatt/oq_heating_curve_strategy.yaml").read_text()
RUNTIME = (ROOT / "openquatt/includes/control/oq_heating_curve_runtime.h").read_text()
class HeatingCurveDemandContractTest(unittest.TestCase):
    def test_yaml_delegates_demand_core_without_moving_wiring(self) -> None:
        for marker in ("platform: pid", "write_action:", "oq_heating_curve_runtime::runtime().write_pid_output"):
            self.assertIn(marker, YAML)
        for marker in ("oq_heat_intent_runtime::room_temperature_fresh", "oq_heat_intent_runtime::evaluate", "oq_curve::decide_demand("):
            self.assertIn(marker, RUNTIME)
        for old_inline in ("recovery_reenter_min_f", "above_stop_band", "restart_bypass_delta_c", "maintain_cap = demand_max"):
            self.assertNotIn(old_inline, YAML)
        self.assertLess(RUNTIME.index("id(oq_curve_oil_return_hold_until_ms) = oil_return.hold_until_ms"), RUNTIME.index("if (demand.valid)"))
    def test_setpoint_raise_reaches_demand_logic(self) -> None:
        self.assertIn("duo_running, intent.next.setpoint_raise_active", RUNTIME)
    def test_hard_overshoot_stop_snapshot(self) -> None:
        # A hard overshoot stop has no room condition and records the hard supply threshold.
        self.assertIn("const bool hard_stop = demand.stop_reason == oq_curve::STOP_HARD_OVERSHOOT;", RUNTIME)
        self.assertIn("stop_snapshot.room_stop_c = room_data_fresh && !hard_stop", RUNTIME)
        self.assertIn(": hard_stop ? oq_curve::hard_overshoot_delta_c(stop_delta_c)", RUNTIME)
    def test_invalid_supply_reset_keeps_off_lock(self) -> None:
        # The reset on an invalid target/supply clears the control state; the off-time lock start must survive it.
        start = RUNTIME.index("if (!std::isfinite(target_c) || !std::isfinite(supply_c)) {")
        branch = RUNTIME[start:RUNTIME.index("} else {", start)]
        capture = branch.index("oq_curve::off_lock_after_invalid_input(")
        reset = branch.index("this->reset_control_();")
        restore = branch.index("id(oq_curve_off_since_ms) = lock.off_since_ms;")
        self.assertLess(capture, reset)
        self.assertLess(reset, restore)
        self.assertLess(reset, branch.index("this->runout_ = lock.runout;"))
        self.assertLess(branch.index("oq_curve::regime_after_invalid_input("), reset)
        self.assertLess(reset, branch.index("id(oq_curve_regime_code) = regime_code;"))
    def test_compressor_state_reaches_demand_logic(self) -> None:
        # A heating-support run for an external unit must not hold the curve's off-time lock.
        self.assertIn("intent.next.setpoint_raise_active, curve_compressor_active_()}", RUNTIME)
        self.assertIn("return compressor_active_() && !id(oq_heating_external_support_run);", RUNTIME)
        self.assertIn("this->runout_ = demand.next.runout;", RUNTIME)
        # A control reset forgets the run-on, so a running compressor does not slide the lock afterwards.
        reset = RUNTIME[RUNTIME.index("void reset_control_() {"):]
        self.assertIn("this->runout_ = oq_curve::RUNOUT_NONE;", reset[:reset.index("\n  }")])
if __name__ == "__main__":
    unittest.main()
