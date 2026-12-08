# Aşama 6B — Gerçek ESP32 üzerinde MOCK fonksiyon testleri

**Tarih:** 13 Kasım 2026
**Durum:** Başarılı
**Kapsam:** USB ile beslenen gerçek kart üzerinde, fiziksel güç devresi bağlı olmadan `esp32dev` MOCK firmware'i, WPA2 erişim noktası ve LittleFS web paneli.

## Kart ve yükleme bilgileri

| Öğe | Doğrulanan bilgi |
|---|---|
| Modül | ESP32-WROOM-32U |
| Çip | ESP32-D0WD-V3, revizyon 3.1 |
| Flash | 4 MB |
| USB-seri dönüştürücü | CP2102 |
| Seri aygıt | `/dev/ttyUSB0` |
| PlatformIO hedefi | `espressif32 @ 8.0.0`, `esp32dev` |
| Framework / seri hızı | Arduino / 115200 baud |
| Dosya sistemi | LittleFS |

Kartta `PROJECT_SIMULATION=1` ile derlenen MOCK firmware ve güncel LittleFS imajı yüklendi. `BoardConfig::kEnablePhysicalGateOutputs` değeri test boyunca `false` kaldı; gerçek gate çıkışı, ADC, sıfır geçiş veya harici güç devresi kullanılmadı.

## Yapılan fonksiyon testleri

| Test | Beklenen | Sonuç |
|---|---|---|
| MANUAL %50 | Seçilen kanalda %50 komut, diğer kanallarda bağımsız durum | PASS |
| AUTO %80 | Sanal LDR girdisiyle AUTO denetiminin hedefe göre tepki vermesi | PASS |
| Üç kanal bağımsızlığı | Kanalların sırasıyla %25 / %50 / %100 komutlarını birbirini değiştirmeden koruması | PASS |
| EN/RESET sonrası başlangıç | Tüm kanalların OFF, RMS komutlarının 0 ve fiziksel çıkış kilidinin kapalı başlaması | PASS |
| Wi-Fi, LittleFS ve panel | WPA2 erişim noktası, DHCP, `http://192.168.4.1/` paneli ve API erişimi | PASS |
| Fiziksel çıkış kilidi | `physicalGateEnabled=false` | PASS |

Web API doğrulamasında üç kanalın başlangıçta OFF olduğu, RMS komutlarının 0 olduğu ve fiziksel gate çıkışının etkin olmadığı görüldü. Bu değerler firmware'in MOCK çalıştığını gösterir; lamba gerilimi veya yük akımı ölçümü değildir.

## Doğrulanmayan fiziksel özellikler

Bu aşama, fiziksel güç elektroniği doğrulaması değildir. Aşağıdakiler hâlâ doğrulanmamıştır:

- 24 V AC altında gerçek lamba yükü, RMS gerilim/akım ve ısıl davranış
- Gerçek LDR bağlantısı, ADC kalibrasyonu ve ölçüm doğruluğu
- Sıfır geçiş algılayıcısının güvenilirliği
- TRIAC, optotriyak, gate direnci ve galvanik izolasyon devresi
- Gerçek ESP32 kesme zamanlaması, 100 µs gate darbesi ve üç kanalın elektriksel izolasyonu
- Wi-Fi yükü altında fiziksel zamanlama davranışı

Bu doğrulamalar için pin eşleştirmesi ve izolasyon/sürücü tasarımı tamamlanmalı; osiloskopla sıfır geçiş–gate gecikmesi, darbe genişliği, sinyal kaybında güvenli kapanma ve yük ölçümleri yapılmalıdır. Bu ölçümler tamamlanana kadar fiziksel gate izni `false` kalmalıdır.
