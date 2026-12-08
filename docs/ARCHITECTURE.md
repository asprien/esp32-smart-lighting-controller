# Firmware mimarisi — Aşama 3

Üç kanalın modları ve ayarları `LightingCore` içinde saklanır. `FirmwareController`, her kanalın bağıl LDR örneğini süzer, OFF/MANUAL/AUTO kararını verir ve RMS gerilim komutunu saniyede en fazla 1,0 bağıl birim değiştirir. AUTO, hedef ile süzülmüş ölçüm arasındaki hataya 0,005 ölü bant ve 2,0 kazanç uygular. OFF komutu hemen sıfırlar. Açılış modu tüm kanallarda OFF'tur.

Komut, güç yüzdesi değil, 24 V kaynağın hedef RMS gerilim oranıdır. İdeal dirençsel yük için ters faz-açısı bağıntısı kullanılır: `Vout/Vin = sqrt(1 - α/π + sin(2α)/(2π))`. 50 Hz'de gecikme `α/(360·50)` saniyedir; 180° tetikleme yok anlamına gelir. 57,6 Ω nominal yükte ideal güç `10·komut²` W'tır. Bu hesap BTA06 üretici modelinin veya gerçek lambanın ölçümü değildir.

## Katmanlar

- `lib/lighting_core/LightingCore.*`: Üç kanalın modu, manuel komutu, hedefi ve son bağıl ışık ölçümü.
- `lib/lighting_core/FirmwareController.*`: Donanımdan bağımsız filtre, kontrol ve faz açısı hesabı. Değerler `ControlSettings` ile ayarlanabilir.
- `lib/lighting_core/GateScheduler.*`: Sanal sıfır geçişleri ve 100 µs darbeleri için deterministik MOCK zamanlayıcı. Darbe süresi `GateSettings` ile ayarlanabilir.
- `src/main.cpp`: ESP32 adaptörü. Varsayılan `PROJECT_SIMULATION=1` halinde sanal sıfır geçişleri üretir, fiziksel GPIO sürmez. Donanım derleme hedefinde ADC örnekleme, sıfır geçiş ISR'si ve üç ayrı GPTimer bulunur.
- `include/BoardConfig.h`: DevKit V1 GPIO eşlemesi, henüz kalibre edilmemiş ADC uç değerleri ve gate darbe süresi. `kEnablePhysicalGateOutputs=false` fiziksel sürmeyi kilitler.
- `lib/lighting_core/ControlService.*`: Web ve mock sunucu için ortak komut doğrulama ve JSON durum sözleşmesi.
- `src/WebPanel.cpp`: LittleFS dosyalarını ve API'yi ESP32 erişim noktasında sunan ayrı FreeRTOS görevi. Kontrol durumu mutex ile korunur.
- `web/`: İnternet gerektirmeyen Türkçe arayüz ve aynı C++ denetleyicisini kullanan yerel mock sunucu.

ESP32 adaptörü 10 ms aralıkla gerçek ADC/kontrol güncellemesi yapar; kontrol hesabı kesme içinde yapılmaz. H11AA1 çıkışındaki HIGH darbenin yükselen kenarı izlenir. Ardışık yükselen kenarlar yalnızca 8–12 ms aralığında geçerliyse senkron kabul edilir. HIGH darbenin gerçek AC sıfırına göre ofseti ölçülmemiştir; faz gecikmesi şu anda yükselen kenara göredir. Fiziksel gate izni kapalıyken üç gate GPIO'su LOW kurulur, timer oluşturulmaz; gerçek LDR ve sıfır geçiş durumları web paneline ulaşır. İzin ileride açılırsa zamanlayıcı kesmeleri önceden hazırlanmış gecikmeye göre çıkışı açıp kapatır; OFF, yeni geçiş ve 15 ms senkronizasyon kaybında bekleyen alarm durdurulur ve çıkış LOW yapılır. ISR yolunun yalnızca **derleme denetimi** yapıldı; fiziksel zamanlama ve elektriksel güvenlik henüz ölçülmedi.

## Test ve kapsam

```bash
bash scripts/check_firmware.sh
pio run -e esp32dev_hardware_check
```

İlk komut fiziksel giriş gerektirmeyen kanal bağımsızlığı, modlar, faz sınırları, darbeler ve sıfır geçiş kaybı testlerini çalıştırır. `bash scripts/check_web.sh` API ve eşzamanlı HTTP testlerini çalıştırır. İkinci komut ISR kodunu derler; `BoardConfig.h` içindeki fiziksel sürme izni kapalı kalır. ADC polaritesi/uç değerleri, izolasyon, optotriyak uygunluğu, 100 µs darbe ve jitter osiloskopla doğrulanmadan fiziksel yük bağlanmamalıdır. Web paneli önceki MOCK firmware ile ESP32 üzerinde test edildi; yeni gerçek giriş hedefi henüz karta yüklenmedi.
