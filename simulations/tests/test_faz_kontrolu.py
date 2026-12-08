"""Donanim gerektirmeyen sayisal dogrulama testleri."""
import sys
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "python"))
from faz_kontrolu import (ACILAR_DEG, FREKANS_HZ, KAYNAK_RMS_V,
                         YUK_OHM, gecikme_us, ideal_rms, sinyaller)


class FazKontroluTesti(unittest.TestCase):
    def setUp(self):
        self.t = np.arange(0, 10 / FREKANS_HZ, 1e-5)

    def test_ideal_sinirlar(self):
        self.assertAlmostEqual(ideal_rms(0), 24.0, places=10)
        self.assertAlmostEqual(ideal_rms(90), 24 / np.sqrt(2), places=10)
        self.assertAlmostEqual(ideal_rms(180), 0.0, places=8)
        self.assertAlmostEqual(gecikme_us(90), 5000.0, places=8)

    def test_sayisal_rms_analitikle_tutar(self):
        for aci in ACILAR_DEG:
            with self.subTest(aci=aci):
                _, vo, io, _ = sinyaller(self.t, aci)
                vrms = float(np.sqrt(np.mean(vo**2)))
                self.assertLess(abs(vrms - ideal_rms(aci)), 0.04)
                self.assertAlmostEqual(float(np.mean(vo * io)), vrms**2 / YUK_OHM, places=8)

    def test_aci_arttikca_guc_azalir(self):
        gucler = [ideal_rms(a)**2 / YUK_OHM for a in ACILAR_DEG]
        self.assertTrue(all(a >= b for a, b in zip(gucler, gucler[1:])))
        self.assertAlmostEqual(gucler[0], 10, places=8)
        self.assertAlmostEqual(gucler[-1], 0, places=8)

    def test_kanal_bagimsizligi(self):
        _, a0, *_ = sinyaller(self.t, 30)
        _, a1, *_ = sinyaller(self.t, 90)
        _, a2, *_ = sinyaller(self.t, 150)
        _, b0, *_ = sinyaller(self.t, 30)
        _, b1, *_ = sinyaller(self.t, 120)  # Yalnizca 2. kanal degisti
        _, b2, *_ = sinyaller(self.t, 150)
        np.testing.assert_array_equal(a0, b0)
        np.testing.assert_array_equal(a2, b2)
        self.assertGreater(np.max(np.abs(a1-b1)), 1.0)

    def test_uygunsuz_parametre_reddi(self):
        with self.assertRaises(ValueError):
            ideal_rms(-5)
        with self.assertRaises(ValueError):
            gecikme_us(90, 0)
        with self.assertRaises(ValueError):
            sinyaller(self.t, 90, yuk_ohm=0)


if __name__ == "__main__":
    unittest.main()
