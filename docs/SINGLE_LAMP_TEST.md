# Tek lamba testi: RMT doğrulamalı sürüm

**Durum (1 Aralık 2026):** Kullanıcı RMT tabanlı `single_lamp_test` fiziksel Kanal 1 MANUAL kontrolünü PASS bildirdi: parlaklık düzgün değişti, görünür titreme yoktu, 3191 gate darbesi üretildi, test sonunda bütün GPIO'lar LOW ve oturum kilitliydi. Bu sonuçlar kullanıcı laboratuvar bildirimidir; gerçek AC sıfır ofseti, gate faz hatası ve lamba RMS ölçümü içermez. Önceki ayrı RMT tanısında 2684 çerçeve/2683 doğrulanmış darbe, bir bozuk çerçeve, sıfır kuyruk/rearm/yakalama hatası ve timeout, son iki STATUS arasında 931/931 doğrulanmış darbe, `qualified_sync=valid` bildirilmişti. HIGH genişliği 465/511/649 µs, tahmini periyot 9400/10000,8/10584 µs (min/ortalama/maksimum).

## Güvenlik ve işleyiş

`single_lamp_test` GPIO27 H11AA1 girişini ESP32 RMT RX ile 1 MHz'de yakalar. 3 µs donanım glitch filtresi, 1500 µs LOW idle ve ayrı şekil/periyot doğrulaması kullanılır. Tek HIGH bölgesi 300–700 µs, periyot 9–11 ms, timeout 15 ms sınırındadır. İlk referanstan sonra iki geçerli aralık senkron için gerekir. Bozuk/eksik/sahte darbe, kuyruk kaybı ve RMT yeniden kurma hatası oturumu kapatır; yakalama hatası yeniden başlatmaya kadar kilitlenir. Senkron toparlansa da oturum kendiliğinden açılmaz.

Ana firmware kilidi `BoardConfig::kEnablePhysicalGateOutputs=false` kalır. Yalnız bu ayrı hedefte Kanal 1 GPIO25, seri `ENABLE CH1 120` izniyle 100 µs gate darbesi üretebilir. GPIO26 ve GPIO23 daima LOW tutulur. Bütün kanallar OFF başlar. İzin için panel hazır, Kanal 1 OFF ve canlı doğrulanmış RMT senkronu gerekir; izin 120 saniyede, `DISABLE`, senkron kaybı veya hatada kapanır. Kanal 1 yalnız MANUAL ve sıfırdan büyük komutta tetiklenebilir. OFF, %0 ve AUTO gate üretmez. Web paneli, Wi-Fi AP, LittleFS, LDR ADC ve denetleyici algoritması korunur.

## Gecikme ve faz sınırı

RMT çerçevesi HIGH tamamlanıp **1500 µs LOW** görüldükten sonra ISR'ye gelir. Bildirilen HIGH aralığıyla donanımsal çerçeve sonu yükselen kenardan yaklaşık **1965–2149 µs** sonradır (ortalama 2011 µs). RMT ISR ve kuyruk/işleme gecikmesi eklenir. Callback zaman damgasından HIGH genişliği ile 1500 µs çıkarılarak yükselen kenar *tahmin edilir*; bilinmeyen ISR gecikmesi tahminde kalır. `DIAG`, kuyruk gecikmesini, tahmini referans yaşını, geçmiş/stale hedef atlamalarını ve gate timer gecikmesini gösterir. Bunlar ISR gecikmesini veya gerçek AC sıfırına göre ofseti doğrudan ölçmez.

Her doğrulanmış çerçeve önce eski gate alarmını kapatır. Gate hedefi tahmini yükselen kenar + denetleyici gecikmesidir. Hedef geçmişse veya 200 µs'den az ilerideyse o yarım periyottaki darbe **atlanır**, anında tetikleme yapılmaz. Referans 3000 µs'den yaşlıysa atlanır; hedef + 100 µs, 10 ms yarım periyoda sığmalıdır. Timer ISR 500 µs'den fazla geç kalırsa veya gate HIGH 300 µs'yi aşarsa izin kapanır.

Örneğin 5000 µs hedefi için nominal çerçeve sonunda yaklaşık 2989 µs kalır. 1667 µs hedefi ve %100 için 0 µs hedefi çerçeve doğrulandığında geçmiştir; bu seviyelerde darbeler atlanır. **%100 bu yöntemle tam iletimi sağlayamaz.** Önceki yarım periyottan tahmin ederek doğrulanmamış yeni yarım periyotta gate açılmaz. H11AA1'in gerçek AC sıfırına göre ofseti ölçülmedi; HIGH genişliğinin yarısı ofset değildir. Fiziksel gate faz doğruluğu ve lamba RMS sonucu henüz doğrulanmadı.

## Kontrollü fiziksel doğrulama

Tekrar veya ileri ölçüm için laboratuvar görevlisi gözetiminde ve trafo prizden çekiliyken bağlantılar, sigortalar ve GPIO25/26/23 LOW tekrar kontrol edilir. Firmware yüklemesi ancak enerjisiz laboratuvar düzeninde yapılır; bu yazılım oturumunda yükleme yapılmadı. `STATUS` ve `DIAG` ile ilk kilit/RMT durumu görülür. Laboratuvar prosedürüyle AC açıldıktan sonra önce **ENABLE vermeden** RMT senkronu, bozuk çerçeve, timeout ve kuyruk/rearm sayıları izlenir. Kararlı senkron doğrulanmadan gate izni verilmez.

Kanal 1 OFF iken `ENABLE CH1 120` verilir. MANUAL %0, %25, %50, %75, %100 sırayla denenir; her birinde `DIAG` içindeki `scheduled`, `past_due_skips`, `stale_skips`, `gate_late`, `gate_HIGH` ve fiziksel GPIO25/lamba davranışı kaydedilir. %100 için atlama beklenir. GPIO26/23 LOW ayrı ayrı ölçülür. Tek kanallı osiloskop, GPIO27 ve GPIO25 veya gerçek AC sıfırını eşzamanlı gösteremez; ofset/faz doğruluğu için uygun çok kanallı ve izole ölçüm gerekir. Anormallikte laboratuvar prosedürüyle AC kesilir, `DISABLE` ve Kanal 1 OFF uygulanır. Test sonunda `DISABLE`/`STATUS` ile LOW ve kilit doğrulanır.

Seri komutlar: `HELP`, `STATUS`, `DIAG`, `ENABLE CH1 120`, `DISABLE`. Kilitli izleme firmware'ine dönüş komutu (yalnız trafo enerjisizken): `pio run -e hardware_monitor -t upload --upload-port /dev/ttyUSB0`. Bu komut bu çalışmada yürütülmedi. Reset/boot aralığındaki GPIO durumu yazılımla garanti edilemez; fiziksel düzenle kontrol edilmelidir.

## Yazılım doğrulaması

RMT entegrasyonunu hazırlayan önceki yazılım oturumunda `bash scripts/check_all.sh`: **29 PASS, 0 FAIL, 0 SKIP**. Sonraki kullanıcı laboratuvar bildirimiyle Kanal 1 MANUAL fiziksel davranışı ayrıca PASS oldu. Bu yazılım test sayısı fiziksel faz/RMS ölçümü değildir.
