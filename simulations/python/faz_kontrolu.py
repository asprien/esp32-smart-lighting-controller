#!/usr/bin/env python3
"""24 V / 50 Hz ideal, simetrik faz acisi kontrolu - uc kanal.

Bu dosya GERCEK TRIYAK ve optotriyak modeli DEGILDIR.
Direncsel yuk ve ideal, gecikmeyle baslayan yarim periyot iletimi varsayilir.
"""
from __future__ import annotations

import argparse
import csv
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

FREKANS_HZ = 50.0
KAYNAK_RMS_V = 24.0
YUK_OHM = 57.6  # 24 V RMS'de 10 W: R = V^2 / P
ACILAR_DEG = [0, 30, 60, 90, 120, 150, 180]
KANAL_ACILARI = [30, 90, 150]
ORNEKLEME_HZ = 1000000  # 1 us: sayisal RMS icin daha yuksek cozunurluk
PERIYOT_ADEDI = 10


def gecikme_us(aci_deg: float, frekans_hz: float = FREKANS_HZ) -> float:
    if frekans_hz <= 0:
        raise ValueError("Frekans sifirdan buyuk olmali")
    if not (0 <= aci_deg <= 180):
        raise ValueError("Aci 0-180 derece arasinda olmali")
    return 1e6 * aci_deg / (360.0 * frekans_hz)


def ideal_rms(aci_deg: float, kaynak_rms_v: float = KAYNAK_RMS_V) -> float:
    if not (0 <= aci_deg <= 180):
        raise ValueError("Aci 0-180 derece arasinda olmali")
    if kaynak_rms_v < 0:
        raise ValueError("Kaynak RMS negatif olamaz")
    a = np.deg2rad(aci_deg)
    katsayi = 1 - a / np.pi + np.sin(2 * a) / (2 * np.pi)
    return float(kaynak_rms_v * np.sqrt(max(katsayi, 0.0)))


def sinyaller(t: np.ndarray, aci_deg: float, kaynak_rms_v: float = KAYNAK_RMS_V,
              frekans_hz: float = FREKANS_HZ, yuk_ohm: float = YUK_OHM):
    if not (0 <= aci_deg <= 180):
        raise ValueError("Aci 0-180 derece arasinda olmali")
    if yuk_ohm <= 0 or frekans_hz <= 0:
        raise ValueError("Direnc ve frekans sifirdan buyuk olmali")
    vin = np.sqrt(2) * kaynak_rms_v * np.sin(2 * np.pi * frekans_hz * t)
    faz = np.mod(2 * np.pi * frekans_hz * t, np.pi)
    iletim = faz >= np.deg2rad(aci_deg)
    if aci_deg == 180:
        iletim = np.zeros_like(iletim, dtype=bool)
    vout = np.where(iletim, vin, 0.0)
    akim = vout / yuk_ohm
    return vin, vout, akim, iletim


def csv_yaz(dosya: Path, basliklar, satirlar):
    with dosya.open("w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(basliklar)
        w.writerows(satirlar)


def grafikler_uret(hedef: Path) -> None:
    hedef.mkdir(parents=True, exist_ok=True)
    n = int(round(PERIYOT_ADEDI * ORNEKLEME_HZ / FREKANS_HZ))
    t = np.arange(n) / ORNEKLEME_HZ
    vin, v90, i90, _ = sinyaller(t, 90)

    # 1) Tek kanalli dalga sekli. Yalnizca iki periyot gosterilir.
    fig, ax = plt.subplots(figsize=(10.0, 4.1))
    goster = t < 2 / FREKANS_HZ
    ax.plot(1000 * t[goster], vin[goster], label="Kaynak gerilimi", lw=1.5)
    ax.plot(1000 * t[goster], v90[goster], label="Yük gerilimi (90°)", lw=1.6)
    ax.set(xlabel="Zaman (ms)", ylabel="Gerilim (V)", title="İdeal dirençsel yükte 90° faz kontrolü")
    ax.grid(True, alpha=0.3)
    ax.legend(loc="upper right")
    fig.tight_layout()
    fig.savefig(hedef / "tek_kanal_90.png", dpi=150)
    plt.close(fig)

    # 2) Acilara gore teorik/numerik gerilim, guc ve zamanlama.
    satirlar = []
    for aci in ACILAR_DEG:
        _, vo, io, _ = sinyaller(t, aci)
        vrms_num = float(np.sqrt(np.mean(vo**2)))
        irms_num = float(np.sqrt(np.mean(io**2)))
        p_num = float(np.mean(vo * io))
        vrms_analitik = ideal_rms(aci)
        satirlar.append((aci, gecikme_us(aci), vrms_analitik, vrms_num,
                        abs(vrms_num-vrms_analitik), irms_num, p_num, 100*p_num/10.0))
    csv_yaz(hedef / "aci_rms_guc.csv",
            ["aci_deg", "gecikme_us", "rms_teorik_v", "rms_sayisal_v",
             "mutlak_hata_v", "rms_akim_a", "ortalama_guc_w", "nominal_guce_oran_yuzde"],
            [[f"{v:.6f}" for v in row] for row in satirlar])

    veriler = np.asarray(satirlar)
    fig, ax = plt.subplots(figsize=(9.5, 4.2))
    ax.plot(veriler[:, 0], veriler[:, 2], "o-", label="RMS teorik (V)")
    ax.plot(veriler[:, 0], veriler[:, 3], "x--", label="RMS sayısal (V)")
    ax.set(xlabel="Tetikleme açısı α (derece)", ylabel="Yük gerilimi RMS (V)",
           title="Teorik ve sayısal RMS karşılaştırması", xticks=ACILAR_DEG)
    ax.grid(True, alpha=0.3)
    ax.legend()
    fig.tight_layout()
    fig.savefig(hedef / "rms_karsilastirma.png", dpi=150)
    plt.close(fig)

    fig, ax = plt.subplots(figsize=(9.5, 4.2))
    ax.plot(veriler[:, 0], veriler[:, 6], "o-")
    ax.set(xlabel="Tetikleme açısı α (derece)", ylabel="Ortalama dirençsel yük gücü (W)",
           title="Açıya göre yükte harcanan güç", xticks=ACILAR_DEG, ylim=(-0.2, 10.5))
    ax.grid(True, alpha=0.3)
    fig.tight_layout()
    fig.savefig(hedef / "guc_aci.png", dpi=150)
    plt.close(fig)

    # 3) Uc kanal: A, B, C icin ayni kaynaktan farkli tetikleme acilari.
    fig, axs = plt.subplots(3, 1, figsize=(10.0, 7.0), sharex=True)
    kisa = t < 2 / FREKANS_HZ
    uc_kanal = []
    for k, (ax, aci) in enumerate(zip(axs, KANAL_ACILARI), start=1):
        _, vo, _, _ = sinyaller(t, aci)
        uc_kanal.append(vo)
        ax.plot(1000 * t[kisa], vo[kisa], label=f"Kanal {k} (α={aci}°)")
        ax.set_ylabel("V (V)")
        ax.grid(True, alpha=0.3)
        ax.legend(loc="upper right")
    axs[-1].set_xlabel("Zaman (ms)")
    fig.suptitle("Üç bağımsız kanalda ideal faz kontrolü")
    fig.tight_layout()
    fig.savefig(hedef / "uc_kanal.png", dpi=150)
    plt.close(fig)

    # Daha kompakt ornek dalga sekli CSV: 2 periyot, 10 us cozunurluk.
    kisa_idx = np.flatnonzero(kisa)[::10]  # CSV dosyasini 10 us adimla kucult
    csv_yaz(hedef / "dalga_sekilleri.csv",
            ["t_s", "vin_v", "vout_90_v", "iout_90_a", "kanal_1_30_v", "kanal_2_90_v", "kanal_3_150_v"],
            [[f"{t[i]:.8f}", f"{vin[i]:.6f}", f"{v90[i]:.6f}", f"{i90[i]:.6f}",
              f"{uc_kanal[0][i]:.6f}", f"{uc_kanal[1][i]:.6f}", f"{uc_kanal[2][i]:.6f}"]
             for i in kisa_idx])

    print("\nAci  Gecikme[us] RMS teorik[V] RMS sayisal[V] Akim RMS[A] Guc[W]")
    for x in satirlar:
        print(f"{x[0]:>3} {x[1]:>12.2f} {x[2]:>13.4f} {x[3]:>14.4f} {x[5]:>11.4f} {x[6]:>7.4f}")
    print(f"\nCiktilar: {hedef.resolve()}")
    print("NOT: Bu yalnizca ideal anahtar + sabit direnc modelidir; gercek BTA06 dogrulamasi degildir.")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description="Ideal 3 kanalli faz kontrolu analizi")
    ap.add_argument("--out", type=Path, default=Path(__file__).resolve().parents[1]/"ornek_sonuclar")
    args = ap.parse_args()
    grafikler_uret(args.out)
