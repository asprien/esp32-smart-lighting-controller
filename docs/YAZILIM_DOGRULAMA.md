# Aşama 5 — Yazılım doğrulama raporu ve Aşama 6B gerçek kart MOCK doğrulaması

**Tarih:** 12–13 Kasım 2026
**Kapsam:** Donanımsız C++ denetleyici, sanal gate zamanlayıcısı, yerel HTTP mock sunucusu, Chrome paneli, Python/MATLAB ideal model, PlatformIO derlemeleri ve USB ile beslenen gerçek ESP32 üzerinde MOCK fonksiyon testi.

## Çalıştırma ve sonuç

Proje kökünden `bash scripts/check_all.sh` komutu bütün yazılım testlerini ve `native`, `esp32dev`, `esp32dev_hardware_check` derlemelerini çalıştırır. Ayrıntılı günlükler `.build/check_all_*.log` içindedir. İlk tam çalıştırmada **12 test grubu PASS, 0 FAIL, 0 SKIP** elde edildi. Buna 10 HTTP testi, 7 yeni native güvenilirlik senaryosu, 5 açılı matematik karşılaştırması ve mevcut C++/Python/Simulink testleri dahildir. Chrome yüklüyse gerçek tarayıcı testi çalışır; yüklü değilse bu test `SKIP` olur ve unittest çıktısında açıkça gösterilir.

| Senaryo | Beklenen | Elde edilen |
|---|---|---|
| Güvenli açılış ve mock sunucu yeniden başlatma | Üç kanal OFF, RMS komutu 0, fiziksel gate kapalı | PASS; yeniden başlatmada ayarlar sıfırlandı |
| Bölge 1 MANUAL %50, Bölge 2 MANUAL %100 | İdeal RMS sırasıyla 12 V ve 24 V | PASS; 12,000 V ve 24,000 V sınırında |
| Bölge 3 AUTO hedef %80, LDR 0→100 | Aydınlandığında komut azalır | PASS; diğer kanalların ayarları korundu |
| MANUAL → AUTO → OFF | OFF anında komut ve gate isteği 0 | PASS |
| Eşzamanlı HTTP komutları | Üç kanalın son ayarları bağımsız | PASS; üç iş parçacığında kanal başına 15 istek |
| Eksik, hatalı ve sınır dışı HTTP komutları | 400/415, önceki ayar korunur | PASS; kanal 0/4, mod, yüzde, tekrar eden ve bilinmeyen alanlar reddedildi |
| Bağlantı kesilmesi | Denetleyici güncellemeyi sürdürür | PASS; HTTP hizmeti dururken mock denetleyici adımları ilerledi |
| Sensör sınırları ve ani değişim | Ölçüm 0–100'e kısılır; AUTO doğru tepki verir | PASS; `-2` ve `2` bağıl girişleri kısıldı, 10%→90% adımı denendi |
| Sabit sensör ve hızlı mod geçişleri | Salınım ve açı sınır aşımı olmaz | PASS; sabit AUTO komut farkı <0,001, 100 hızlı geçişte açı 0–180° |
| Sıfır geçiş kaybı ve geri gelmesi | Gate kapanır, iki geçerli geçişten sonra senkron olur | PASS; 15 ms zaman aşımı sonrası bütün sanal gate'ler kapandı |
| Gate bağımsızlığı ve OFF | Farklı gecikmeler, OFF kanalında darbe yok | PASS; %100 kanal 0 µs, %50 kanal ara gecikme, OFF kanal 10.000 µs |
| Chrome paneli | Üç bölgedeki mod, hedef, LDR ve ideal RMS API ile tutarlı | PASS; sabit sanal LDR ile DOM/API karşılaştırıldı |

## Matematiksel karşılaştırma

24 V RMS, 50 Hz, 57,6 Ω ideal dirençsel yük için firmware `idealLoadRms`, Python ve MATLAB arşivindeki **analitik** sütunlar karşılaştırıldı. Toleranslar: kullanıcı tablosuna karşı `±0,0001 V`; Python/MATLAB analitik CSV değerlerine karşı `±0,00001 V`; ters açı hesabı `±0,002°`; tam mikrosaniyeye yuvarlanan gecikme `±0,5 µs`. HTTP'nin üç ondalık RMS biçimi için `±0,005 V`, panelin bir ondalık gösterimi için aynı biçimlendirme kullanıldı.

| Açı | Firmware ideal RMS | Python/MATLAB ideal RMS | Sonuç |
|---:|---:|---:|---|
| 30° | 23,651456 V | 23,651456 V | PASS |
| 60° | 21,526527 V | 21,526527 V | PASS |
| 90° | 16,970563 V | 16,970563 V | PASS |
| 120° | 10,611722 V | 10,611722 V | PASS |
| 150° | 4,075370 V | 4,075370 V | PASS |

Python ve MATLAB sayısal dalga örneklerinin küçük örnekleme hatası vardır; karşılaştırma analitik referanslarla yapıldı. Simulink `test_model()` bu çalışmada MATLAB üzerinden tekrar çalıştı ve geçti. Simulink'in ayarlanabilir lamba/sensör geri beslemesi ile firmware'in harici LDR girdisi aynı fiziksel sistem olarak kalibre edilmemiştir. **BTA06-600C PSpice üretici modeli ideal anahtarla eşdeğer sayılmadı; gerçek BTA06 RMS ölçümü yapılmadı.**

## Mimari ve derleme

HTTP mock sunucusu `web/mock_bridge.cpp` üzerinden aynı `FirmwareController`, `LightingCore`, `ControlService` ve `GateScheduler` C++ uygulamasını kullanır. ESP32 REST komutları da `ControlService` üzerinden uygulanır. Python tarafı HTTP ayrıştırma ve test sinyali sağlar; ikinci bir kontrol algoritması içermez. Chrome testi panelin tarayıcıda render edilen değerlerini mock API ile karşılaştırır. ESP32 üzerindeki HTTP çalışma zamanı, Aşama 6B'de gerçek kartta WPA2 ve LittleFS ile başarıyla doğrulandı.

Yerel Wi-Fi dosyası yokken derlemeler geçti; bu durumda AP bilinçli olarak kapalıdır. Geçici **örnek** `WifiSecrets.local.h` ile AP kod yolu da ayrıca derlendi, dosya Git dışındaki `.build/` alanına taşındı. AP etkin `esp32dev`: RAM **47.904 / 327.680 bayt (%14,6)**, flash **1.074.244 / 1.310.720 bayt (%82,0)**. AP etkin `esp32dev_hardware_check`: RAM **47.944 bayt (%14,6)**, flash **1.081.496 bayt (%82,5)**. Bunlar derleme boyutlarıdır; çalışma zamanı serbest bellek ölçümü değildir.

## Hatalar, sınırlar ve fiziksel doğrulama

İlk Chrome karşılaştırmasında zamanla değişen sanal LDR iki farklı anda okununca test başarısız oldu. Test sabit sanal LDR ile yeniden çalıştırıldı ve geçti. Üretim kontrol kodunda bu aşamada değişiklik gerekmedi. Son çalıştırmada başarısız test yoktur.

## Aşama 6B — Gerçek ESP32 üzerinde MOCK fonksiyon testi

13 Kasım 2026'da ESP32-WROOM-32U (ESP32-D0WD-V3 rev 3.1, 4 MB flash, CP2102 `/dev/ttyUSB0`) üzerinde güncel MOCK firmware ve LittleFS yüklendi. MANUAL %50, AUTO %80, üç kanal bağımsızlığı (%25 / %50 / %100), EN/RESET sonrası güvenli başlangıç, WPA2/LittleFS/web paneli ve `physicalGateEnabled=false` kontrollerinin tümü geçti. Ayrıntılı test kaydı [ESP32 gerçek kart testleri](ESP32_GERCEK_KART_TESTLERI.md) belgesindedir.

Kalan riskler: gerçek ESP32 kesme gecikmesi ve Wi-Fi yükü altında 100 µs gate darbesi, optotriyak/izolasyon ve sıfır geçiş devresi, ADC kalibrasyonu, BTA06 ısıl/elektriksel davranışı, gerçek lamba parlaklığı ve lux ilişkisi ile AP bağlantı dayanımının uzun süreli davranışı doğrulanmadı. Osiloskopla sıfır geçiş–gate gecikmesi ve darbe genişliği, kayıp sinyalde kapanma, üç kanal izolasyonu, yük RMS/akım/ısı, ADC uç değerleri ve AP yükü altındaki zamanlama ölçülmelidir. GPIO eşlemesi 30 Kasım entegrasyonunda tanımlandı; güvenlik kilidi bu ölçümlerden önce etkinleştirilmemelidir.
