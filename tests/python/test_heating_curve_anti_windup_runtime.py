"""Run the production curve integral reset with the MAINTAIN floor flag it depends on.

The demand decision is the real pure logic; the floor flag assignment and
``integral_reset_required`` are copied from the runtime. Entities are stubs.
"""

from pathlib import Path
import re
import tempfile
import unittest

from tests.support.cpp import COMPILE_TIMEOUT_SECONDS, RUN_TIMEOUT_SECONDS, compiler_command
from tests.support.process import run_process


ROOT = Path(__file__).resolve().parents[2]
RUNTIME = ROOT / "openquatt/includes/control/oq_heating_curve_runtime.h"


HARNESS = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include "openquatt/includes/control/oq_heating_curve_logic.h"
#define id(x) x
struct Value { float state = NAN; };
struct Pid {
  float integral = 0.0f;
  float get_integral_term() const { return integral; }
} oq_heating_curve_pid;
int oq_heat_mode_code = 1, oq_control_mode_code = 2;
bool oq_water_temp_hard_trip_active = false, oq_curve_heat_request_active = true;
Value oq_supply_target_temp{28.0f}, oq_system_supply_temp{28.6f}, hp1_working_mode{2.0f}, hp2_working_mode{0.0f};
int hp1_last_applied_level = 1, hp2_last_applied_level = 0;
struct Runtime {
  bool maintain_floor_active_{false};
  float effective_supply_target(float local_curve_c) const { return local_curve_c; }
  static bool working_mode_heating_(float mode) { return std::isfinite(mode) && std::lround(mode) == 2; }
  void decide(float pid_output, float supply_c, float room_c) {
    const int demand_max_f = 20;
    const auto demand = oq_curve::decide_demand(
        {1000U, pid_output, 28.0f, supply_c, room_c, 22.0f, true, false, 1, demand_max_f, false},
        oq_curve::control_profile("Stable"), {true, 0, 0, false, false, 2});
    oq_curve_heat_request_active = demand.next.heat_request_active;
    // FLOOR_ASSIGNMENT
  }
  // RESET_METHOD
};
int main() {
  Runtime runtime;
  // Mild Duo case: one unit at level 1 just above target, cold room, PID at zero.
  runtime.decide(0.0f, 28.6f, 20.6f);
  assert(oq_curve_heat_request_active && runtime.maintain_floor_active_);
  oq_heating_curve_pid.integral = -0.3f;
  assert(runtime.integral_reset_required());
  // A zero or positive integral is left alone while the unit delivers heat.
  oq_heating_curve_pid.integral = 0.0f;
  assert(!runtime.integral_reset_required());
  // When the PID itself asks for at least one step the floor does not hold, so no reset.
  runtime.decide(0.5f, 27.6f, 20.6f);
  assert(oq_curve_heat_request_active && !runtime.maintain_floor_active_);
  oq_heating_curve_pid.integral = -0.3f;
  assert(!runtime.integral_reset_required());
  return 0;
}
'''


class HeatingCurveAntiWindupRuntimeTest(unittest.TestCase):
    def test_negative_integral_resets_while_floor_holds(self) -> None:
        runtime = RUNTIME.read_text()
        assignment = re.search(r"^ *this->maintain_floor_active_ = oq_curve::maintain_floor_holds\([^;]*;", runtime, re.M)
        self.assertIsNotNone(assignment, "Production floor flag assignment not found")
        method = re.search(r"  bool integral_reset_required\(\) const \{.*?\n  }", runtime, re.S)
        self.assertIsNotNone(method, "Production integral_reset_required not found")
        harness = HARNESS.replace("// FLOOR_ASSIGNMENT", assignment.group().strip())
        harness = harness.replace("// RESET_METHOD", method.group())
        with tempfile.TemporaryDirectory(prefix="openquatt-curve-windup-") as directory:
            source = Path(directory) / "test.cpp"
            source.write_text(harness)
            for duo in (1, 0):
                with self.subTest(duo=duo):
                    binary = Path(directory) / f"test-{duo}"
                    compiled = run_process(
                        compiler_command("-I", str(ROOT), f"-DOQ_TOPOLOGY_DUO={duo}") +
                        [str(source), "-o", str(binary)], timeout=COMPILE_TIMEOUT_SECONDS,
                        capture_output=True, text=True,
                    )
                    self.assertEqual(compiled.returncode, 0, compiled.stdout + compiled.stderr)
                    result = run_process([str(binary)], timeout=RUN_TIMEOUT_SECONDS, capture_output=True, text=True)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
