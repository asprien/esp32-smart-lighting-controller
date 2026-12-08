# Gate zamanlaması laboratuvar testi

**Tarih:** 1 Aralık 2026  
**Durum:** Test firmware'i hazır ve derlendi; karta yüklenmedi, gate darbeleri osiloskopla ölçülmedi. Trafo prizden çekili kalmalıdır.

## Yeni fiziksel gözlemler

Aşağıdakiler kullanıcı tarafından bildirilen laboratuvar sonuçlarıdır; bu yazılım çalışmasında yeniden ölçülmedi.

| Ölçüm / test | Bildirilen sonuç |
|---|---|
| Trafo sekonderi | 24 V AC |
| H11AA1 ile gerçek sıfır geçiş algılama | PASS |
| AC kesilmesi ve geri gelmesinde senkron kaybı / toparlanması | PASS |
| H11AA1 çıkışı | Yaklaşık 100 Hz, 10 ms periyot, HIGH 3,28 V, Vpp 3,32 V, HIGH genişliği yaklaşık 470 µs |
| Üç DC gate sürücüsü, gerçek LDR ve web paneli | PASS |

Gerçek AC sıfırına göre H11AA1 kenar ofseti **ölçülmedi**. 470 µs darbenin yarısı kesin ofset değildir. Fiziksel anahtar geçici olarak çıkarılmış, sigortalar korunmuştur; bu nedenle test öncesi trafonun **prizden fiziksel olarak çekili** olduğu doğrulanmalıdır. Tek kanallı osiloskop vardır.

## Test firmware'i

`gate_timing_test` ana `src/main.cpp` ve web panelini derlemeye almaz; yalnızca `src/gate_timing_test.cpp` kullanır. `BoardConfig::kEnablePhysicalGateOutputs=false` değişmez ve test hedefi bunu derleme zamanında doğrular. Açılışta GPIO25/26/23 LOW çıkış yapılır. Yalnızca `ARM NO_AC` ardından `RUN ...` seri komutları, seçilen GPIO'da en fazla 2 saniye darbe üretir. ARM 30 saniyede sona erer; her RUN sonrasında yeniden ARM gerekir. `STOP`, süre sonu, yazılımsal referans aralığı 8–12 ms dışına çıkması, 15 ms referans kaybı veya 300 µs üzerinde HIGH algılanması çıkışları LOW yapar.

100 Hz referans, harici jumper gerektirmeyen `esp_timer` görev callback'i ile 10 ms aralıkta üretilir. İlk iki geçerli referans kenarından sonra üç ayrı 1 MHz ESP32 donanım timerı gate alarmı kurar. Her kanalda darbe genişliği komutu 100 µs'tir. Zamanlama yük veya gerçek AC sıfırı için kalibre edilmemiştir. Kod, gecikmiş bir alarmı atlar ve bekleyen eski alarmın yeni çevrimde erken gate açmasını zaman damgasıyla engeller. Seri istatistikler ESP32 `micros()` zaman damgalarından elde edilir; fiziksel osiloskop ölçümü değildir.

| Açı | Yazılımsal referanstan beklenen gecikme |
|---:|---:|
| 30° | 1667 µs |
| 60° | 3333 µs |
| 90° | 5000 µs |
| 120° | 6667 µs |
| 150° | 8333 µs |

## Yükleme ve seri terminal komutları

Bu komutlar **hazırlanmıştır, bu çalışmada çalıştırılmadı**. Önce trafo fişinin prizden çekili olduğunu ve güç devresinin enerjisiz olduğunu doğrulayın. Seri aygıt farklıysa `pio device list` ile bulun.

```bash
pio run -e gate_timing_test
pio run -e gate_timing_test -t upload --upload-port /dev/ttyUSB0
pio device monitor -p /dev/ttyUSB0 -b 115200
```

Seri terminalde her komutun sonuna Enter basın. Tek kanallı probla her GPIO'yu sırayla ölçmek için örnek sıra:

```text
HELP
STATUS
ARM NO_AC
RUN CH1 30
ARM NO_AC
RUN CH1 60
ARM NO_AC
RUN CH1 90
ARM NO_AC
RUN CH1 120
ARM NO_AC
RUN CH1 150
STOP
```

Sonra aynı beşli diziyi `CH2` ve `CH3` ile tekrarlayın. `RUN ALL 90` üç kanalı birlikte çalıştırır; tek probla kanalları ayrı ayrı incelemek daha elverişlidir. Her RUN yaklaşık 2 saniyedir; seri terminal referans aralığı ve seçili kanal için gecikme ile HIGH genişliğinin örnek sayısı, min/ortalama/maksimum değerleri, geç kalan atlanan darbeler ve güvenlik kapanma nedenini basar. Gerçek değerleri ölçmeden tabloya PASS yazmayın.

## Tek kanallı osiloskopla ölçüm

1. Trafo fişi çekiliyken prob toprak klipsini yalnızca ESP32 DC GND'ye bağlayın. AC sekonder veya triyak uçlarına prob toprak klipsi bağlamayın.
2. Prob ucunu önce GPIO25'e bağlayın. `RUN CH1 90` için yükselen kenara tetikleyin; HIGH genişliğini ve yaklaşık 10 ms tekrar aralığını ölçün. Test bitince çizginin LOW'a döndüğünü doğrulayın. Sonra GPIO26 ve GPIO23 için tekrarlayın.
3. Her kanal için 30°, 60°, 90°, 120° ve 150° komutlarını verip seri istatistikleri kaydedin. Osiloskop ekranındaki 100 µs darbe genişliğini ayrıca kaydedin. Kayıp referans veya `STOP` sonrasında LOW'u doğrulayın.

Tek kanallı prob aynı anda yazılımsal referans ve gate kenarını gösteremez. Dolayısıyla referans–gate mutlak gecikmesi ve kanallar arası eşzamanlılık doğrudan osiloskopla doğrulanamaz; seri `micros()` istatistikleri yaklaşık iç zamanlamadır. Gerçek AC sıfırına göre faz açısını ölçmek için eşzamanlı ikinci kanal veya ayrı bir ölçüm düzeni gerekir. `gate_timing_test` AC enerjiliyken kullanılmamalıdır.

## Yazılım doğrulama sonucu

`bash scripts/check_all.sh` son çalıştırmada **18 PASS, 0 FAIL, 0 SKIP** verdi. Bu sonuç yeni beş açılık gecikme/100 µs sınır regresyonunu, mevcut testleri ve `native`, `esp32dev`, `esp32dev_hardware_check`, `hardware_monitor`, `gate_timing_test` derlemelerini içerir. `gate_timing_test` hedefinde yalnızca `gate_timing_test.cpp` kaynak dosyası derlenir. Fiziksel gate dalga şekli henüz ölçülmediği için gate zamanlama testi PASS olarak işaretlenmedi.

## Test sonrası güvenli dönüş

Önce `STOP` ve `STATUS` ile çıkışların LOW olduğunu doğrulayın; trafo fişi çekili kalsın. Ardından kilitli gerçek giriş firmware'ine dönün:

```bash
pio run -e hardware_monitor -t upload --upload-port /dev/ttyUSB0
pio device monitor -p /dev/ttyUSB0 -b 115200
```

`hardware_monitor` derleme zamanında fiziksel gate izninin `false` olduğunu doğrular. Geri dönüş yüklemesi de bu çalışmada yapılmadı. ESP32 reset/boot aralığındaki LOW seviyesi yazılımla garanti edilemez; harici sürücü devresinin güvenli durumu ayrıca ölçülmelidir.
