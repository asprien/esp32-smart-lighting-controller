# Üç bölgeli aydınlatma — fiziksel donanım entegrasyonu

> **Tarihsel aşama kaydı:** Bu tarihte bekleyen deneyler daha sonra yapılmış olabilir. Güncel fiziksel sonuçlar ve açık hatalar için [test özetine](testing.md) bakın.

**Tarih:** 30 Kasım 2026  
**Durum:** GPIO eşlemesi ve güvenli izleme yazılımı hazır; karta yeni firmware yüklenmedi, trafo enerjilendirilmedi.

## Donanım ve GPIO eşlemesi

| İşlev | Bileşen | ESP32 pini |
|---|---|---:|
| Bölge 1–3 ışık girişi | 3 × GL5528 LDR | GPIO32, GPIO33, GPIO34 |
| Bölge 1–3 triyak sürücü komutu | 3 × BC337, 3 × MOC3052M, 3 × BTA06-600TW | GPIO25, GPIO26, GPIO23 |
| Sıfır geçiş algılama | H11AA1 | GPIO27 |

Kart ESP32 DevKit V1 / WROOM-32'dur. Güç kaynağı izole 24 V AC / 50 Hz / 50 VA trafodur; yükler 3 × 24 V / 10 W halojen lambadır. LDR pinleri ADC1 üzerindedir. `kEnablePhysicalGateOutputs=false` korunur.

## Bildirilen fiziksel testler

Bu sonuçlar entegrasyon girdisi olarak kullanıcı tarafından bildirildi; bu yazılım çalışmasında tekrarlanmadı.

| Deney | Bildirilen sonuç |
|---|---|
| ESP32 besleme | PASS |
| Üç LDR ve ADC okuma | PASS |
| H11AA1, trafo kapalı testi | PASS |
| Üç bağımsız DC sürücü testi | PASS |
| MOC3052M giriş akımı | Kanal 1 yaklaşık 19,44 mA; diğer kanallar için ölçüm bildirilmedi |
| Güç devresi montajı ve enerjisiz kontroller | PASS |
| Sigorta ve anahtar montajı | PASS |

Gerçek AC sıfır geçiş, yapay sıfır geçiş, gate darbe zamanlaması ve lamba testleri **yapılmadı**. Bu başlıklar için PASS sonucu yoktur.

## Yazılım entegrasyonu

- `BoardConfig.h` fiziksel GPIO eşlemesini içerir ve gate çıkış izni `false` kalır.
- `esp32dev` önceki MOCK firmware davranışını korur. `esp32dev_hardware_check` ve yeni `hardware_monitor`, gerçek ADC ile GPIO27 yükselen kenarını kullanır. `hardware_monitor` kilidin kapalı olmasını `static_assert` ile derleme koşulu yapar.
- Gerçek girişlerin kurulması gate izninden bağımsızdır. MOCK ve gerçek giriş hedeflerinde GPIO25/26/23 `setup()` başlangıcında LOW çıkış yapılır. Kilitli gerçek giriş hedefinde gate timerları kurulmaz. Web paneli üç LDR'nin gerçek ADC örneklerinden türetilen `ldrPercent` değerlerini ve geçerli sıfır geçiş senkronizasyonunu gösterecek şekilde aynı API/LittleFS/Wi-Fi yolunu kullanır. MANUAL, AUTO ve OFF komutları kontrol hesabında çalışır; hiçbir mod fiziksel gate'i açmaz.
- ADC için 0 ve 4095 uç değerleri henüz fiziksel olarak kalibre edilmemiştir. Paneldeki yüzde lux değildir; LDR bölücü polaritesi de doğrulanmalıdır.
- H11AA1 çıkışı sıfır geçiş çevresinde HIGH darbe üretir. Yazılım darbenin **yükselen kenarını** izler, 8–12 ms aralıklı iki kenardan sonra senkron kabul eder ve 15 ms kayıpta senkronu düşürür. Yükselen kenarın gerçek AC sıfırına göre ofseti ölçülmedi; faz gecikmesi kalibre edilmiş fiziksel açı olarak yorumlanmamalıdır.
- Fiziksel gate yolunda OFF, yeni kenar veya senkronizasyon kaybı alarmı durdurup GPIO'yu LOW yapar. ISR, geçerli senkron ve izin yoksa LOW yapar. Timer/ISR davranışı yalnızca derleme ve taşınabilir mantık testleriyle denetlendi; ESP32 üzerinde osiloskop doğrulaması bekliyor.

ESP32 reset/boot süresinde firmware henüz GPIO süremez. Bu aralıktaki LOW seviyesi harici sürücü devresine bağlıdır; güç katı bağlıyken fiziksel olarak ayrıca ölçülmelidir. Yazılımın `setup()` başlangıcında LOW kurması bu ölçümün yerini tutmaz.

## Yazılım doğrulama

`bash scripts/check_all.sh` bu değişikliklerden sonra **15 PASS, 0 FAIL, 0 SKIP** verdi. Bu çalıştırma mevcut yerel C++, Python, web ve Simulink testlerini, yeni `tests/test_hardware_integration.cpp` regresyonunu ve `native`, `esp32dev`, `esp32dev_hardware_check`, `hardware_monitor` derlemelerini içerdi. Yeni regresyon pinleri, kilitli durum JSON'unu, üç bağımsız LDR değerini, alarm iptalini ve senkronizasyon toparlanmasını denetler. Derleme ve sanal testler fiziksel gate darbesi, AC ofseti veya lamba davranışı için PASS değildir.

## Sonraki laboratuvar sırası

1. Trafo kapalıyken kart ve kabloları yeniden incele; gate GPIO25/26/23'ün açılış, OFF, MANUAL ve AUTO durumlarında LOW kaldığını ölç. Ayrı bir oturumda `hardware_monitor` yüklenmesi kararlaştırılana kadar bu adım yapılmış sayılmaz.
2. İzole 24 V AC kaynağı kontrollü olarak devreye alıp H11AA1 GPIO27 HIGH darbesinin genliğini, genişliğini, 10 ms kenar aralığını ve gerçek AC sıfırına göre ofsetini osiloskopla ölç. Kayıp ve gürültülü kenarda panel senkron durumunu kontrol et; gate kilidi kapalı kalır.
3. Trafo kapalıyken yapay sıfır geçiş darbeleriyle kenar kabul penceresini, 15 ms kayıp tepkisini ve tüm gate GPIO'larının LOW kaldığını doğrula.
4. Bu verilerden sonra gate zamanlaması için ayrı bir deney planı ve incelemesi yap; ölçülen ofset ve ADC polaritesini/kalibrasyonunu yazılıma işle. Gate iznini bu entegrasyonun parçası olarak açma.
5. Gate çıkışı ancak ayrı doğrulama aşamasında etkinleştirilirse 100 µs darbe genişliği, üç kanal bağımsızlığı, OFF/kayıp sinyal kapanması, Wi-Fi yükü altında jitter ve ardından lamba RMS/akım/ısıl davranışı ölçülmeli. Her aşamanın sonucu ayrı kaydedilmeli.
