# ESP32 ilk USB yükleme kılavuzu

Bu kılavuz yalnızca **USB ile beslenen, harici güç devresi bağlanmamış** önceki MOCK denemesi içindir. Doğrulanan kart ESP32-WROOM-32U (ESP32-D0WD-V3 rev 3.1, 4 MB flash) olup CP2102 üzerinden `/dev/ttyUSB0` olarak görülmüştür; `esp32dev` bu kart için kullanılan genel derleme hedefidir. Bu aşamada `PROJECT_SIMULATION=1` ile üç sanal LDR ve sanal sıfır geçiş çalışır. GPIO eşlemesi artık `BoardConfig.h` içinde tanımlıdır; fiziksel gate izni hâlâ `false` değerindedir. Yeni `hardware_monitor` hedefi ayrı bir laboratuvar aşamasıdır ve henüz karta yüklenmemiştir.

## Bugün: kart olmadan hazırlık

Proje kökünde:

```bash
bash scripts/check_all.sh
bash scripts/prepare_web_assets.sh
pio run -e esp32dev
pio run -e esp32dev_hardware_check
pio run -e esp32dev -t buildfs
```

`include/WifiSecrets.local.h` dosyası bu bilgisayarda Git dışında oluşturuldu ve yalnızca kullanıcı tarafından okunabilir. Yüklemeden önce yerel düzenleyicide SSID ile parolayı kontrol edin; gerçek parolayı Git'e, ekran görüntüsüne veya paylaşılan günlük dosyasına koymayın. Dosya yoksa `include/WifiSecrets.example.h` şablonundan oluşturup benzersiz, 8–63 karakterlik WPA2 parolası belirleyin. Şablondaki örnek parola kullanılmamalıdır. Bu dosya olmadan firmware derlenir ama erişim noktası başlamaz. Web dosyaları `web/` kaynaklarından Git dışındaki `data/` dizinine kopyalanır; `buildfs` bu dizinden LittleFS imajı üretir.

## MOCK firmware yükleme ve kontrol listesi

1. **USB ve seri port:** Harici 24 V AC, LDR, sıfır geçiş veya gate devresini bağlamayın. Kartı USB ile bağlayın; `pio device list` ile portu bulun. Gerekirse kabloyu ve USB veri özelliğini kontrol edin.
2. **Kart kimliği ve voltaj:** Bu kılavuzdaki doğrulanan kart ESP32-WROOM-32U / ESP32-D0WD-V3 rev 3.1 / 4 MB flash'tır. Başka bir kart kullanılıyorsa model/çip/flash, besleme ve GPIO mantık seviyilerini yeniden doğrulayın; `esp32dev` hedefi uyuşmuyorsa uygun PlatformIO kart kimliğini seçin. Bu doğrulama fiziksel pin ataması veya güç devresini etkinleştirme yetkisi vermez.
3. **Firmware:** Doğrulanan kart profili ve port ile `pio run -e esp32dev -t upload --upload-port <PORT>` çalıştırın. `<PORT>` yerine saptanan `/dev/ttyUSB…` veya `/dev/ttyACM…` yolunu yazın.
4. **LittleFS:** `bash scripts/prepare_web_assets.sh` ardından `pio run -e esp32dev -t uploadfs --upload-port <PORT>` çalıştırın. Gerekirse kartı yeniden başlatın. Firmware, LittleFS bağlanamazsa AP'yi açmaz; bu durumda önce dosya sistemi yüklemesini kontrol edin.
5. **Seri monitör:** `pio device monitor -p <PORT> -b 115200` ile `Three-zone MOCK mode; gate GPIOs disabled` ve `Web panel: http://192.168.4.1` iletilerini arayın. Monitörden Ctrl+C ile çıkın.
6. **Wi-Fi ve panel:** Yerel yapılandırmadaki SSID/parolayla ESP32 ağına bağlanın; internet bağlantısı beklemeyin. Tarayıcıda `http://192.168.4.1/` adresini açın. Telefon mobil veriye dönerse ESP32 ağına bağlı kaldığını kontrol edin.
7. **Üç kanal:** Açılışta üç kanalın OFF ve ideal RMS değerlerinin 0 V olduğunu görün. Her bölgede ayrı ayrı MANUAL %50, AUTO hedef değişimi ve OFF akışını deneyin; diğer bölgelerin ayarları korunmalı. LDR yüzdeleri sanal sinyal olarak değişmelidir. Gösterilen RMS ideal matematiksel değerdir, fiziksel ölçüm değildir.
8. **Güvenli yeniden başlatma:** USB güç kesip yeniden bağlayın veya reset düğmesini kullanın. Üç kanal yeniden OFF başlamalı, `physicalGateEnabled` false kalmalı. Gerçek GPIO gate darbesi veya yük testi yapmayın.

Bu akış, Aşama 6B'de gerçek kart üzerinde MOCK modunda başarıyla uygulandı: firmware, LittleFS, WPA2 erişim noktası ve web paneli doğrulandı. Fiziksel ADC, sıfır geçiş, TRIAC/gate ve 24 V AC testleri bu kapsamın dışındadır; ayrıntı için [gerçek kart MOCK test raporuna](ESP32_GERCEK_KART_TESTLERI.md) bakın.

## Kısa hata giderme

| Belirti | Kontrol |
|---|---|
| Port görünmüyor | Veri taşıyan USB kablosu, USB bağlantısı, sürücü ve `pio device list`; kartı çıkarıp takınca port değişimini karşılaştırın. |
| Yükleme başlamıyor | Kart kimliği, seçilen port, başka seri monitörün portu kullanması ve kartın kendi BOOT/RESET yönergesi. |
| `Web AP disabled: create...` | `include/WifiSecrets.local.h` dosyasını ve firmware'i yeniden derleyip yükleyin. |
| `invalid local Wi-Fi settings` | SSID boş olmamalı; WPA2 parolası 8–63 karakter olmalı. |
| `LittleFS assets unavailable` | `prepare_web_assets.sh`, `buildfs`, `uploadfs` ve yeniden başlatmayı kontrol edin. |
| Panel açılmıyor | Seri monitörde AP adresini, cihazın ESP32 ağına bağlı olduğunu ve `http://192.168.4.1/` adresini doğrulayın. |
| Panel açılıyor, sensörler sabit | Yüklenen firmware'in bu aşamadaki `esp32dev` MOCK sürümü olduğunu ve seri monitörde hata olmadığını kontrol edin. |

Bu ilk denemeden sonra kart profili, flash kapasitesi ve besleme doğrulanabilir. Gerçek ADC, sıfır geçiş ve gate devresi için ayrıca izolasyon, sürücü ve zamanlama ölçümleri gerekir; bu kılavuz fiziksel triyak entegrasyonuna izin vermez.
