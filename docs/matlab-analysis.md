# MATLAB and model analysis

[README](../README.md) · [Testing](testing.md)

## Assumptions and equations

[`simulations/matlab/faz_kontrolu_analiz.m`](../simulations/matlab/faz_kontrolu_analiz.m) uses $V_s=24\ \mathrm{V}_{\mathrm{RMS}}$, $f=50\ \mathrm{Hz}$, $R=57.6\ \Omega$ for one nominal 10 W resistive lamp. The model assumes a perfect switch and firing angle $0\le\alpha\le\pi$ from the **actual AC voltage zero**. For a 10 ms half-cycle, ideal delay is $t_d=(\alpha/\pi)10{,}000\ \mu s$.

$$V_{\mathrm{load,RMS}}=V_s\sqrt{1-\frac{\alpha}{\pi}+\frac{\sin(2\alpha)}{2\pi}},\qquad I_{\mathrm{RMS}}=\frac{V_{\mathrm{load,RMS}}}{R},\qquad P=\frac{V_{\mathrm{load,RMS}}^2}{R}.$$

At the development floor of 3,200 µs, $\alpha=57.6^\circ$ **only if the reference coincides with actual AC zero**, which has not been established. The ideal formula then yields approximately 90.8% of the 24 V source RMS. This is a command/model boundary, not a measured lamp voltage or savings figure. A real halogen filament's resistance changes with temperature, so $57.6\ \Omega$ is nominal rather than a constant physical load.

![Final report Figure 5: ideal phase-angle waveforms](images/phase-angle-waveforms.png)

![Final report Figure 6: ideal RMS voltage against angle](images/rms-voltage-vs-angle.png)

![Final report Figure 7: ideal load power against angle](images/load-power-vs-angle.png)

## Reproduce and inspect

```bash
# Python dependencies for the local numerical model
python3 -m venv .venv
.venv/bin/pip install -r simulations/requirements.txt
python3 simulations/python/faz_kontrolu.py
python3 -m unittest discover -s simulations/tests
# Optional: requires a MATLAB installation
matlab -batch "run('simulations/matlab/faz_kontrolu_analiz.m')"
```

The MATLAB script writes model CSV/PNG results under `simulations/ornek_sonuclar_matlab/`; the Python model writes under `simulations/ornek_sonuclar/`. The three-zone Simulink model and its test are in `simulations/simulink/`. Archived PSpice netlists/results are in `simulations/pspice/`; third-party manufacturer model files remain excluded pending redistribution review. The report's figures are original report media copies, whereas the simulation directories contain generated model artifacts. None of these files is an instrument recording of physical lamp RMS, real power, luminous output or efficiency.
