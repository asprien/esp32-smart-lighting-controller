# GPIO27 ek kenar tanısı

**Durum:** Yazılımsal tanı hedefi ve native regresyonları hazırlandı. Sonraki tanı sürümünde darbe genişliği ve HIGH/LOW kararlılığı da doğrulanır. Bu çalışmada firmware yüklenmedi, trafo enerjilendirilmedi, fiziksel neden çözülmüş veya yeni algoritma donanımda PASS kabul edilmedi.

## Kullanıcının bildirdiği ölçüm

`single_lamp_test` tanısında GPIO27 IRQ `configured`; `edges=5668`, `accepted=1684`, `short=3983`, `long=0`, `timeouts=0`, `last_short=4 µs` (önceki örnekte yaklaşık 472 µs), kabul edilen aralıklar min 9464, ortalama 9522,1, maks 9999 µs; `valid_streak=0`, `sync=invalid`. Session kilitli ve üç gate LOW olarak bildirildi. Bu sayılar bu yazılım çalışmasında yeniden ölçülmedi.

Sonraki fiziksel tanıda kullanıcı `raw_edges=99015`, `rejected_short=77472`, filtrelenmiş ortalama periyot `10001,8 µs`, `candidate_sync=valid`, `qualified_sync=invalid` bildirdi. Osiloskop tamamen ayrılınca da ek kenarlar sürdü. HIGH genişliği yaklaşık `470 µs`; düşen kenar yavaş ve `3–4 µs` aralıklı ek kenarlar görüldü. Bunlar kullanıcı ölçümleridir; ek kenarların elektriksel kaynağı henüz belirlenmedi.

Kodda doğrulanan sorun: `single_lamp_test`, 8 ms'den kısa ham ek kenarda senkronu düşürür **ve** `lastCrossUs` zaman damgasını o ek kenara taşır. Sonraki ana kenar 10 ms yerine yaklaşık 10 ms − 470 µs = 9530 µs görünebilir. 4 µs ek kenarlar da seriyi sürekli sıfırlar. `hardware_monitor` ise 8 ms'den kısa kenarda erken döner; zaman damgasını korur. Fiziksel ek kenarın kaynağı (sinyal, kablo, giriş veya ISR yolu) henüz saptanmadı. Yaklaşık 470 µs HIGH darbe genişliği gerçek AC sıfırına göre faz ofseti değildir.

## Ayrı ve kilitli yaklaşım

`zero_cross_diagnostic` GPIO27 `CHANGE` kesmesini ve **yalnızca giriş kararlılığını denetleyen** 1 MHz donanım zamanlayıcısını kullanır. GPIO25/26/23 açılışta ve döngüde LOW yapılır; gate timerı, `ENABLE` komutu veya HIGH yazımı yoktur. `BoardConfig::kEnablePhysicalGateOutputs=false` derleme zamanında zorunludur. `single_lamp_test` ve ana firmware değiştirilmedi.

Tanı iki zaman damgası tutar:

- **Ham:** Her IRQ kenarında güncellenir. Ham kenar/periyot sayıları, min/ortalama/maksimum, kısa ve uzun sayıları ayrı gösterilir.
- **Aday filtre:** 8 ms'den kısa ham kenar aday zaman damgasını değiştirmez. Aday periyot yalnızca 8–12 ms ise kabul edilir. 12 ms üstü aralık yeni başlangıç kenarı sayılır. 15 ms kenar kaybı senkronu düşürür. İki ardışık geçerli aday aralık `candidate_sync` üretir.

Parazitli çevrim, `clean_streak` değerini sıfırlar. `qualified_sync` için **iki ardışık parazitsiz ve geçerli aralık** gerekir; sürekli 4 µs parazit, 8 ms'lik sahte aday aralıklara denk gelse bile `qualified_sync` vermez. `candidate_sync` yalnızca tanı bilgisidir. **İki göstergenin hiçbiri gate izni vermez.** Kısa kenarların ilk mi sonraki mi olduğu yalnızca yazılımla ayırt edilemeyebilir; aday zaman damgası gerçek AC sıfırının kalibre edilmiş yeri değildir.

### Darbe doğrulayan yeni tanı

Yeni `PULSE` satırları eski `LEGACY` sayılarından ayrıdır. ISR, gözlenen bütün seviye değişimlerini (`raw rises/falls`), belirsiz tekrarları ve düşen kenar sıçramalarını sayar. İlk yükselen kenardan sonra donanım zamanlayıcısı **80 µs kararlı HIGH** kontrolü yapar. Darbe **300–700 µs HIGH** aralığında düşmeli; son düşüşten sonra **80 µs kararlı LOW** doğrulanmalıdır. LOW penceresinde 3–4 µs yeniden yükselme olursa pencere yeniden başlar, aynı darbenin ikinci referansı üretilmez. Kontrol planlanan andan **200 µs'den fazla gecikirse** darbe reddedilir ve senkron düşer. Gözlenemeyen ISR kenarları ve GPIO eşik belirsizliği yazılımla yok edilemez.

Tam darbe geçince yalnızca **ilk gözlenen yükselen kenarın zaman damgası** aday referans olur. Referans periyodu **9–11 ms** olmalı; iki ardışık geçerli periyot senkron sağlar. Erken tam genişlikli sahte darbe reddedilir ve senkron düşer; eksik yarım periyot veya AC kesintisi **15 ms** sonunda senkronu düşürür. Yeni geçerli periyotlar olmadan toparlanma yoktur. Tam doğru genişlikte ve tam doğru fazda gelen sahte darbe gerçek darbeden yazılımla ayırt edilemez; bu algoritma fiziksel güvenlik onayı değildir.

**Gecikme ve faz hesabı:** Yaklaşık `470 µs` ölçülmüş HIGH genişliği ve `80 µs` LOW kararlılık penceresiyle doğrulama en erken yaklaşık `550 µs` sonra tamamlanır; 50 Hz şebekenin `10 ms = 180°` yarım periyodunda bu **9,9°** teslim gecikmesidir. Seçilen 300–700 µs genişlik aralığında planlanan teslim gecikmesi `380–780 µs` (**6,84–14,04°**); izin verilen en çok 200 µs timer gecikmesi eklenirse üst sınır `980 µs` (**17,64°**) olur. `PULSE validation delay` gerçek yazılım zaman damgalarından min/ortalama/maksimum verir. Referansın zaman damgası ilk yükselen kenarda tutulduğu için bu bekleme geçmişe dönük zaman damgasını kaydırmaz; **referansın canlı kullanılabilirliği** gecikir. GPIO eşiği/ISR gecikmesi ve H11AA1'in gerçek AC sıfırına ofseti ölçülmediğinden toplam fiziksel faz hatası hesaplanamaz. Bu referans gate yoluna bağlanmadı.

**RMT değerlendirmesi:** İlk değerlendirmede RMT filtre ticklerinin 1 MHz alıcı çözünürlüğünü kullandığı varsayılmıştı. Klasik ESP32'de giriş filtresi **80 MHz APB saatinden** sayar ve 255 tick üst sınırı yaklaşık **3,19 µs**'tir. Bu nedenle 4 µs ek kenarlar yalnızca RMT giriş filtresiyle güvenilir biçimde giderilemez. Aşağıdaki yeni RMT hedefi bağımsız darbe yakalamayı tanılar; fiziksel sonucu görülmeden gate referansı olarak kullanılmaz. [ESP32 RMT sürücü kaynağı](https://github.com/espressif/esp-idf/blob/master/components/esp_driver_rmt/src/rmt_rx.c), [RMT alıcı API'si](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/peripherals/rmt.html).

### Son fiziksel sonuç ve bağımsız RMT tanısı

Kullanıcının son `zero_cross_diagnostic` ölçümü: `RAW callbacks=10116`, `rises=2895`, `falls=2895`, `ambiguous=4326`, `premature_rises=761`; `VERIFIED widths=634`, `references=634`, `gaps=426`, `timeouts=426`; `rejected_high=0`, `rejected_period=0`, `late_checks=0`. Doğrulanan HIGH `457/471,7/484 µs`, periyot `9980/9998,1/10016 µs`, ortalama doğrulama gecikmesi `567 µs`. `qualified_sync=invalid` iken eski yükselen kenar filtresi `candidate_edges=2894`, `rejected_short=1`, `qualified_sync=valid` bildirdi. İki `STATUS` arasında **986 yükselen kenara karşı yalnızca 332 doğrulanmış darbe** var; aradaki 654 farkı (%66,3) ağırlıklı olarak doğrulama durumunun sıfırlanması açıklıyor. `STATUS` örnekleme sınırına denk gelen darbeler küçük fark yaratabilir. Bunlar yeni RMT firmware'inin ölçümleri değildir.

`CHANGE` ISR bir kenarın türünü donanımdan okumuyor; ISR çalıştığında GPIO27'nin **o andaki** seviyesini okuyor. Yavaş düşen kenar ve 3–4 µs ek geçiş sırasında birkaç kesme aynı seviye olarak okunabiliyor. Bu tekrarlar `ambiguous` sayacını artırıp doğrulama durumunu sıfırlıyor. Sonraki gerçek yükseliş, LOW kararlılığı yeniden kurulmadan gelirse `premature_rises` artıyor. Darbe bütünü kaçınca 15 ms timeout, izleyen darbede boşluk oluşuyor. `rejected_high=0` ve `late_checks=0`, yakalanan darbelerde genişlik veya zamanlayıcı gecikmesinin bu kayıpları açıklamadığını gösteriyor. Kesme gecikmesi, GPIO eşik davranışı ve gerçek elektriksel gürültünün katkısı yalnızca sayaçlarla birbirinden ayrıştırılamaz; fiziksel kök neden çözülmüş sayılmaz.

Yeni **`zero_cross_rmt_diagnostic`** hedefi GPIO `CHANGE` ISR'ini hiç kurmaz. GPIO27'yi 1 MHz RMT RX ile yakalar; giriş filtresi `3 µs`, çerçeve bitişi `1500 µs` kararlı seviye eşiğidir. RMT donanımının ölçtüğü HIGH genişliği `300–700 µs` ve çerçeve biçimi sınanır; bitişte GPIO27'nin LOW olduğu ayrıca örneklenir. Bir geçerli çerçeve yalnızca bir aday referans üretir. Yaklaşık yükselen kenar zamanı, RMT bitiş ISR zamanından HIGH genişliği ve 1500 µs eşik çıkarılarak hesaplanır; ISR teslim gecikmesi bilinmediği için faz kalibrasyonu değildir. İki ardışık `9–11 ms` tahmini periyot gerekir. Ek sembol, sahte/eksik darbe, 15 ms kayıp, kuyruk taşması veya RMT yeniden kurma hatası senkronu düşürür; kuyruk/yeniden kurma hatası yeniden başlatmaya kadar kilitli kalır. `STATUS` RMT çerçeve, sembol, hata, genişlik ve tahmini periyotları; son iki ham RMT sembolünü gösterir. Bu hedefte de GPIO25/26/23 LOW, gate izni yoktur. RMT'nin 4 µs geçişleri temizleyip temizlemediği **fiziksel olarak ölçülmedi**.

470 µs HIGH ve 1500 µs boşluk eşiği için RMT sonucu yükselen kenardan en erken yaklaşık **1970 µs** sonra teslim edilir; bu 10 ms yarım periyotta yaklaşık **35,46°** teslim gecikmesidir. ISR gecikmesi ve gerçek AC sıfırı ofseti ayrıca bilinmez. RMT çıktısı **gate zamanlamasına bağlanmaz**.

RMT alımı `STATUS` yazdırılırken de ISR'den yeniden başlatılır. Ancak seri çıktı veya işlem yükü kuyruk taşmasına yol açarsa tanı güvenli biçimde `capture_faults` üretir. RMT'nin `qualified_sync=valid` sonucu bile gerçek AC sıfırına göre ofseti ölçmez ve gate sürme izni vermez.

## Test ve sonraki fiziksel adım

Native regresyonları 4 µs ve 470 µs ek kenarları, sürekli paraziti, eksik yarım periyodu ve AC kesintisi/toparlanmasını kapsar.

Yeni darbe doğrulayıcı regresyonları ayrıca 470 µs tam darbeyi, düşen kenarda 3–4 µs sıçramayı, kısa/sürekli paraziti, yanlış fazda tam genişlikli sahte darbeyi, eksik darbeyi, AC kesintisini ve geç zamanlayıcı kontrolünü kapsar. `PULSE qualified_sync`, yeni doğrulayıcının sonucudur; eski `FILTER candidate_sync/qualified_sync` yalnızca kıyas içindir.

`bash scripts/check_all.sh` sonucu **29 PASS, 0 FAIL, 0 SKIP**. Mevcut testler, yeni RMT doğrulama regresyonları ve `native`, `esp32dev`, `esp32dev_hardware_check`, `hardware_monitor`, `gate_timing_test`, `single_lamp_test`, `zero_cross_diagnostic`, `zero_cross_rmt_diagnostic` derlemeleri geçti. `git diff --check` temizdir.

RMT hedefinin daha sonra laboratuvar kullanımı için trafo fişi çekiliyken hazırlanmış komutları:

```bash
pio run -e zero_cross_rmt_diagnostic -t upload --upload-port /dev/ttyUSB0
pio device monitor -p /dev/ttyUSB0 -b 115200
```

Bu komutlar **çalıştırılmadı**. Laboratuvar gözetiminde sonraki kontrollü ölçümde yalnızca `STATUS` kullanılır; hedefte gate açma komutu yoktur. RMT `raw_done`, `shape_verified`, `malformed`, `rearm_errors`, son ham semboller ve `qualified_sync` birlikte değerlendirilmelidir. Fiziksel sonuçlar görülmeden hiçbir tanı referansı `single_lamp_test` gate yoluna taşınmamalıdır.
