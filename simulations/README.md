# Güç Elektroniği Simülasyonları

## Ortak varsayımlar

| Parametre | Değer |
| --- | --- |
| AC kaynak | 24 V RMS, 50 Hz |
| Kaynak tepe gerilimi | yaklaşık 33,94 V |
| Yük | 57,6 ohm sabit direnç (tam iletimde 10 W) |
| İncelenen açılar | 30°, 60°, 90°, 120°, 150° |
| İdeal gate zaman işareti | 100 mA, 100 us |

Bu değerler ideal dirençsel yük içindir. Gerçek lamba direnci sıcaklığa bağlıdır; parlaklık yüzdesi, güç yüzdesi ve faz açısı birbirinin doğrudan karşılığı değildir.

## Python ve MATLAB

Python simülasyonu ve testleri `python/` ile `tests/` altındadır. Sonuçlar `ornek_sonuclar/` içinde izlenir. Çalıştırmak için:

```bash
python3 -m venv .venv
.venv/bin/pip install -r simulations/requirements.txt
bash scripts/check_stage2.sh
```

MATLAB betiği `matlab/faz_kontrolu_analiz.m`, mevcut çıktılar ise `ornek_sonuclar_matlab/` altındadır. MATLAB sonuçları ideal sayısal analizin bağımsız karşılaştırmasıdır; donanım ölçümü değildir.

İdeal simetrik faz kontrolü için referans denklem:

```text
V_rms = 24 * sqrt(1 - alpha/pi + sin(2*alpha)/(2*pi))
```

| Açı | Teorik RMS |
| ---: | ---: |
| 30° | 23,6515 V |
| 60° | 21,5265 V |
| 90° | 16,9706 V |
| 120° | 10,6117 V |
| 150° | 4,0754 V |

## PSpice arşivi

PSpice dosyaları `pspice/` altında iki ayrı model olarak düzenlenmiştir:

- `ideal_triyak/`: `VSWITCH` tabanlı ideal iki yönlü anahtar. Netlistler ve Windows'ta PSpice for TI 23.1 ile alınmış grafikler/`.out` günlükleri bulunur.
- `gercek_triyak/`: ST BTA06-600C alt devresi ve iki kutuplu ideal 100 mA, 100 us gate akım darbeleri. Bu devre bir optotriyak sürücüsü değildir.
- `modeller/bta06/`: yerel ST model paketi için yol ve lisans yönergeleri.

Her iki arşivde de Windows'ta beş açı için PSpice işi başarıyla sonlanmıştır (`JOB CONCLUDED`; arşiv JSON'larında çıkış kodu 0). Bu kanıt, Linux'ta PSpice çalıştırıldığı anlamına gelmez. Ham Probe `.dat` dosyaları açık sayısal formata dönüştürülmediği için BTA06 RMS değerleri hesaplanmamış ve ideal sonuçlarla aynı gösterilmemiştir.

Arşivlenmiş `.dat`, `.prb`, `.mif` ve makineye bağlı JSON dosyaları yerelde korunur ama Git tarafından izlenmez. Nihai PNG grafikler, `.cir` netlistleri ve başarılı küçük `.out` günlükleri Git için uygundur. Ayrıntılar:

- [PSpice dizin rehberi](pspice/README.md)
- [Gerçek triyak çalışması](pspice/gercek_triyak/README.md)
- [İdeal ve gerçek model ayrımı](pspice/GERCEK_TRIYAK_DOGRULAMA.md)
