"""Compare archived MATLAB/Python ideal results with the native firmware model."""

import csv
import math
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EXPECTED = {30: 23.6515, 60: 21.5265, 90: 16.9706, 120: 10.6117, 150: 4.0754}


def rows(path, angle_key, theoretical_key):
    with path.open(newline="", encoding="utf-8-sig") as handle:
        return {int(float(row[angle_key])): float(row[theoretical_key])
                for row in csv.DictReader(handle)}


python = rows(ROOT / "simulations/ornek_sonuclar/aci_rms_guc.csv", "aci_deg", "rms_teorik_v")
matlab = rows(ROOT / "simulations/ornek_sonuclar_matlab/aci_rms_guc_matlab.csv",
              "Aci_deg", "Vrms_teorik_V")
native = subprocess.check_output([str(ROOT / ".build/reference_values")], text=True)
assert len(native.splitlines()) == 5
for line in native.splitlines():
    angle_text, rms_text, recovered_text, delay_text = line.split(",")
    angle, rms, recovered, delay = int(angle_text), float(rms_text), float(recovered_text), int(delay_text)
    assert angle in EXPECTED
    assert math.isclose(rms, EXPECTED[angle], abs_tol=0.0001)
    assert math.isclose(rms, python[angle], abs_tol=0.00001)
    assert math.isclose(rms, matlab[angle], abs_tol=0.00001)
    assert math.isclose(recovered, angle, abs_tol=0.002)
    assert abs(delay - angle * 1_000_000 / (360 * 50)) <= 0.5
    print(f"PASS ideal_rms_{angle}: firmware={rms:.6f} V, MATLAB={matlab[angle]:.6f} V, Python={python[angle]:.6f} V")
