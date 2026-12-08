# ESP32 Akıllı Aydınlatma Denetleyicisi

[Türkçe] · **[English](README.md)**

Bu proje, **tek fazlı 24 V AC kaynak** üzerinde çalışan üç bağımsız aydınlatma bölgesini ESP32 ile denetler. Üç LDR'nin ADC değerleri, H11AA1 sıfır geçiş sinyali ve yerel web komutları işlenir; RMT RX doğrulanmış referansa göre triyak tetikleme zamanı planlanır. **Üç fazlı sistem değildir.**

![Gerçek proje web paneli; kanallar kapalı](docs/images/web-dashboard.png)

> **Yalnız izole 24 V AC laboratuvar beslemesi için mühendislik prototipi; doğrudan şebekeye bağlanmaz.** Tek ve üç lamba MANUAL, üç lamba AUTO işlevleri laboratuvarda gözlemlendi. Ancak `final_hardware` dayanıklılık testinde CH2 gate HIGH yazılımsal sınırı 156–158 µs oldu ve 150 µs eşiği aşıldığı için çıkışlar kapandı. MCPWM darbe deneyinin yalnızca yazılım testleri ve derlemeleri geçti; fiziksel kabulü ve uzun süreli kararlılığı doğrulanmadı.

## Öne çıkan özellikler

- Birbirinden bağımsız OFF, MANUAL ve AUTO modları; kanal başına kalıcı LDR ADC uç nokta kalibrasyonu.
- H11AA1 darbesinin RMT RX ile genişlik, periyot ve sinyal biçimi doğrulaması.
- `http://192.168.4.1/` adresinde LittleFS üzerinden yerel Wi-Fi paneli; internet gerektirmez.
- Açık ve süre sınırlı laboratuvar çıkış izni; açılışta, OFF, DISABLE, senkron kaybında ve hatada LOW.
- Ana kilitli firmware, ayrı fiziksel test hedefleri ve AC enerjisiz MCPWM araştırma hedefi.
- Otomatik derleme ve test grupları: **38/38 PASS**; bu sonuç fiziksel kabul anlamına gelmez.

![Son rapordan özgün tek fazlı, üç bölgeli sistem şeması](docs/images/system-architecture.png)

## Donanım ve GPIO

| Bileşen | Adet / değer |
| --- | --- |
| ESP32 DevKit V1 / WROOM-32 | 1 |
| GL5528 LDR | 3 |
| BC337, MOC3052M, BTA06-600TW | Her birinden 3 |
| H11AA1 | 1 |
| İzole trafo | 24 V AC / 50 Hz / 50 VA |
| Halojen lamba | 3 × 24 V / 10 W |

| Kanal | LDR ADC | Triyak sürücü |
| --- | ---: | ---: |
| 1 | GPIO32 | GPIO25 |
| 2 | GPIO33 | GPIO26 |
| 3 | GPIO34 | GPIO23 |

H11AA1: **GPIO27**. Ana firmware'in `BoardConfig::kEnablePhysicalGateOutputs` değeri **false** durumundadır. [Bağlantılar ve kalibrasyon](docs/hardware.md).

## Faz açısı, sıfır geçiş ve teorik model

50 Hz beslemede yarım periyot 10 ms, sıfır geçiş olayı yaklaşık 100 Hz'dir. Nominal 24 V / 10 W lamba için model direnci 57,6 Ω alınır. İdeal dirençsel model:

$$V_{\mathrm{RMS}}=V_s\sqrt{1-\frac{\alpha}{\pi}+\frac{\sin(2\alpha)}{2\pi}},\qquad P=\frac{V_{\mathrm{RMS}}^2}{R}.$$

3.200 µs geliştirme alt gecikmesi modelde yaklaşık **%90,8 ideal RMS komutu** üst sınırına karşılık gelir. Bu, ölçülmüş lamba RMS gerilimi veya gerçek AC sıfırına göre kalibre edilmiş açı değildir. H11AA1'in yaklaşık 470 µs HIGH darbesi, sıfır ofsetini tek başına belirlemez. [MATLAB analizi](docs/matlab-analysis.md).

![Son rapordaki ideal faz açısı dalga şekilleri](docs/images/phase-angle-waveforms.png)

## Firmware, zamanlama ve güvenlik

`src/main.cpp` kilitli genel uygulamadır. `final_hardware`, RMT doğrulaması, üç GPTimer, web paneli ve NVS LDR kalibrasyonu olan **ayrı laboratuvar kabul adayıdır**. `ENABLE ALL 120` yalnızca uygun başlangıç koşullarında en fazla 120 saniyelik izin verir. ISR ile kapanan gate darbesinin 150 µs sınırını aşabildiği görüldü; bu açık hatadır.

`hardware_pulse_test` üç MCPWM timer/operator ve kanal başına iki comparator kullanarak 100 µs donanımsal HIGH/LOW aralığını AC enerjisiz, yapay 100 Hz referansla araştırır. `final_hardware` içine taşınmadı; fiziksel osiloskop sonucu bekleniyor. [Firmware hedefleri](docs/firmware.md) · [MCPWM test yöntemi](docs/HARDWARE_PULSE_TEST.md).

## Web paneli ve LDR

Panelde mod, kanal komutu, bağıl LDR değeri, teorik açı/RMS ve uygulanabilir fiziksel gecikme sınırı gösterilir. `GET /api/status` ve `POST /api/channels/{1|2|3}` kullanılır. Kalibrasyon 0–4095 ADC kod aralığında, en az 100 kod açıklığıyla yapılır ve NVS'ye kaydedilir. Raporun 0/4095, 0/3667 ve 3/4095 örnekleri **lux değildir**. [Web arayüzü](docs/web-interface.md).

## Fiziksel gözlemler ve sınırlar

| Kayıt | Sonuç / sınır |
| --- | --- |
| RMT | 3.541 alınan, 3.540 doğrulanan çerçeve; ortalama 10.008,8 µs periyot; 1 biçim hatası, 0 kuyruk kaybı/zaman aşımı; son akademik rapor |
| H11AA1 osiloskop | Yaklaşık 470 µs HIGH darbe |
| GPIO25 osiloskop | Yaklaşık 107 µs HIGH, yaklaşık 3,32 V; **AC enerjisiz önceki geliştirme testi** |
| Tek/üç lamba | MANUAL PASS; üç lamba AUTO kullanıcı gözlemi PASS; fotometrik ölçüm yok |
| Nihai GPTimer dayanıklılığı | **FAIL:** CH2 156–158 µs yazılımsal HIGH, 150 µs eşik aşıldı; güvenli LOW kapanma |
| MCPWM fiziksel test | **Yapılmadı** |

![Özgün laboratuvar prototipi](docs/images/hardware-prototype.jpg)

[Kaynakları ve tüm ölçüm sınırları](docs/testing.md). İdeal MATLAB grafikleri gerçek RMS, gerçek güç, enerji tasarrufu veya parlaklık ölçümü olarak yorumlanmamalıdır.

## Başlangıç, derleme ve yükleme

PlatformIO CLI, Python 3 ve C++17 derleyicisi gerekir. MATLAB/Simulink isteğe bağlı analiz bağımlılığıdır.

```bash
python3 -m venv .venv
.venv/bin/pip install -r simulations/requirements.txt
bash scripts/check_all.sh
pio run -e native
pio run -e hardware_monitor
pio run -e final_hardware
pio run -e hardware_pulse_test
```

Güvenli ve izinli laboratuvar ortamında **kilitli izleme firmware'i** için `pio run -e hardware_monitor -t upload` kullanılabilir. Panel için `include/WifiSecrets.example.h` örneğinden Git dışı `include/WifiSecrets.local.h` hazırlanır; ardından `bash scripts/prepare_web_assets.sh` ve `pio run -e hardware_monitor -t uploadfs` çalıştırılır. Bu yayın hazırlığında yükleme ve AC enerjilendirme yapılmadı. [Ayrıntılı komutlar](docs/firmware.md#build-and-flash).

## Depo düzeni ve açık konular

`src/`, `include/`, `lib/lighting_core/` firmware; `web/` panel; `tests/` ve `scripts/` doğrulama; `simulations/` MATLAB, Python, Simulink, PSpice; `docs/` teknik kayıtlar ve özgün rapor görselleridir. Gerçek AC sıfır ofseti, H11AA1 ringing kaynağı, üç kanal MCPWM fiziksel darbe genişliği, lamba RMS/güç ve uzun süreli güvenilirlik açıktır. Sonraki adım AC enerjisiz üç kanal/Wi-Fi osiloskop kabulü, ardından gerekli görülürse final entegrasyonu ve yeniden fiziksel kabul testidir.

## Katkıcılar, lisans ve kaynaklar

Onaylı katkıcılar: **Mustafa Serdar Sökmen**, **Sude Yılmaz** ve **Sıla Kara**. Firmware, devre tasarımı, modelleme, laboratuvar testleri ve belgeleme ortak çalışmalardır; kişi bazında doğrulanmamış rol atanmamıştır. Özgün akademik rapor, öğrenci numaraları ve kişisel iletişim bilgileri depoya eklenmedi. Proje [MIT lisansı](LICENSE) ile yayımlanır. Görsellerin kaynağı ve kullanımı [görsel kökenleri](docs/testing.md#image-provenance) bölümündedir. Kaynaklar: [Espressif RMT](https://docs.espressif.com/projects/esp-idf/en/v5.3/esp32/api-reference/peripherals/rmt.html), [Espressif MCPWM](https://docs.espressif.com/projects/esp-idf/en/v5.3/esp32/api-reference/peripherals/mcpwm.html), [PlatformIO](https://docs.platformio.org/en/latest/platforms/espressif32.html).

[Yayın kaydı](docs/publication-readiness.md), içerik ve gizlilik denetimini özetler.
