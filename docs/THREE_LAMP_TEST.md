# Üç lamba RMT laboratuvar testi

> **Tarihsel aşama kaydı:** Aşağıdaki ilk hazırlık durumu daha sonraki lamba testlerinden öncedir. Güncel gözlemler için [test özetine](testing.md) bakın.

**Durum (1 Aralık 2026):** `three_lamp_test` yalnızca yazılımda hazırlandı; firmware yüklenmedi, trafo enerjilendirilmedi. Kullanıcının önceki `single_lamp_test` fiziksel sonucu: Kanal 1 MANUAL kontrol PASS, düzgün parlaklık değişimi, görünür titreme yok, 3191 gate darbesi ve test sonunda üç GPIO LOW/oturum kilitli. Bu sonuçlar yeni üç kanal hedefinin fiziksel PASS sonucu değildir.

## Yazılım düzeni

GPIO27 H11AA1 girişi, başarılı RMT RX şekil/periyot doğrulayıcısını kullanır. 300–700 µs HIGH, 9–11 ms periyot ve 15 ms timeout sınırları korunur. GPIO25, GPIO26 ve GPIO23 için üç **ayrı 1 MHz donanım timerı** ve 100 µs gate darbeleri vardır. Her kanalın MANUAL/AUTO/OFF modu ve LDR geri bildirimi bağımsızdır. Bütün kanallar açılışta OFF, bütün gate pinleri LOW başlar. Ana firmware kilidi `BoardConfig::kEnablePhysicalGateOutputs=false` kalır; yalnız ayrı test hedefi seri `ENABLE ALL 120` komutuyla en fazla 120 saniye izin açar. Komut için üç kanalın da OFF olması, web panelinin hazır olması ve canlı doğrulanmış RMT senkronu gerekir. `DISABLE`, süre sonu, senkron kaybı, bozuk darbe, kuyruk/rearm hatası, geç timer alarmı veya aşırı uzun HIGH bütün timerları durdurur ve üç GPIO'yu LOW yapar. Toparlanan senkron oturumu kendiliğinden açmaz.

RMT çerçevesi HIGH darbesi ve 1500 µs LOW beklemesinden sonra tamamlanır. Tahmini yükselen kenar zaman damgasında ölçülmemiş ISR gecikmesi vardır; gerçek AC sıfır ofseti de bilinmez. Bu nedenle fiziksel gate gecikmesi en az **3200 µs** olur: 3000 µs azami işleme yaşı + 200 µs timer hazırlık payı. Daha yüksek güç isteği fiziksel tetikleme açısından bu sınıra sıkıştırılır; referans yaşlıysa veya hedef geçmişse darbe atlanır. 3200 µs, ideal dirençsel modelde yaklaşık **%90,8 RMS komutu üst sınırına** karşılık gelir. Bu gerçek lambada ölçülmüş RMS ya da AC sıfırına göre faz sınırı değildir. Web paneli her kanal için sınırı, uygulanabilir gecikmeyi ve komutun sınırlandığını gösterir; temel MANUAL/AUTO algoritmasını değiştirmez. AUTO yüksek hedefte fiziksel sınıra dayanabilir ve hedef aydınlığa erişemeyebilir.

## Kontrollü test sırası

1. Laboratuvar görevlisiyle **trafo prizden çekiliyken** üç çıkışın bağlantısını, sigortaları, yükleri ve GPIO25/26/23 LOW durumunu kontrol edin. Boot/reset aralığı yazılımla garanti edilmediğinden fiziksel gate girişlerinin de güvenli kaldığını doğrulayın. Tek kanallı osiloskopla üç GPIO aynı anda ölçülemez.
2. Enerjisiz düzende web varlıklarını hazırlayın. Gerekirse LittleFS ve firmware'i elle yükleyin; aşağıdaki komutlar bu çalışmada çalıştırılmadı. Açılışta `STATUS` ile `session=locked`, bütün kanallar OFF ve çıkışlar LOW; `DIAG` ile RMT/timer durumunu kontrol edin.
3. Laboratuvar prosedürüne göre izole 24 V AC açıldığında, **önce ENABLE vermeden** `STATUS`/`DIAG` ile kararlı `sync=valid`, bozuk çerçeve, timeout, kuyruk kaybı ve rearm hatasını inceleyin. Senkron kararlı değilse gate izni vermeyin.
4. Üç kanal OFF iken `ENABLE ALL 120` verin. Önce her kanalı tek tek MANUAL %0, %25, %50, %75, %100 ile deneyin; diğerleri OFF kalsın. Sonra iki ve üç kanalı aynı anda farklı MANUAL seviyelerinde deneyin. `STATUS` ve `DIAG` ile kanal başına pulse/scheduled/past_due/stale/gate_late/gate_HIGH sayaçlarını kaydedin. Yüksek komutun fiziksel 3200 µs gecikmeye sınırlandığını panelde kontrol edin.
5. Her kanalı tek tek AUTO moduna alıp kendi LDR'sine verilen değişimin yalnız o kanalı etkilediğini gözleyin; diğer kanallarda MANUAL/OFF davranışını koruyun. Üç AUTO birlikte ve Wi-Fi paneli kullanılırken senkron/timing sayaçlarını izleyin. Gerçek RMS, gerçek AC sıfırına göre açı ve eşzamanlı üç gate kenarı ancak uygun çok kanallı/izole ölçümle doğrulanabilir.
6. Herhangi bir anormallikte laboratuvar prosedürüyle AC'yi kesin, `DISABLE` verin, üç kanalı OFF yapın. Normal bitişte de `DISABLE`/`STATUS` ile üç GPIO LOW ve oturum kilitli durumunu doğrulayıp trafoyu prizden çekin. 120 s timeout veya senkron kaybı sonrası yeniden izin kendiliğinden açılmamalıdır.

Proje kökünde, trafo enerjisiz ve laboratuvar kontrolünde **elle kullanılacak** komutlar:

```bash
bash scripts/prepare_web_assets.sh
pio run -e three_lamp_test -t uploadfs --upload-port /dev/ttyUSB0
pio run -e three_lamp_test -t upload --upload-port /dev/ttyUSB0
pio device monitor -p /dev/ttyUSB0 -b 115200
```

Seri komutlar: `HELP`, `STATUS`, `DIAG`, `ENABLE ALL 120`, `DISABLE`. Test sonrası trafo enerjisizken kilitli `hardware_monitor` hedefine elle dönüş: `pio run -e hardware_monitor -t upload --upload-port /dev/ttyUSB0`. Port adı laboratuvar bilgisayarında farklı olabilir. Wi-Fi parolası rapor/terminal çıktısına yazılmamalıdır.

## Doğrulama sınırı

Native regresyon, üç kanalın bağımsız MANUAL/AUTO/OFF politikası, eşzamanlı/ayrı gate hedefleri, RMT senkron kaybı ve üst sınır JSON alanlarını denetler. PlatformIO derlemesi üç donanım timerı kodunun derlenebildiğini gösterir. Üç timerın gerçek eşzamanlı jitterı, üç fiziksel gate darbesi, lamba davranışı ve AUTO/LDR sonucu ancak laboratuvarda ölçülebilir; şu anda PASS değildir.

## RMT kuyruk gecikmesi incelemesi (2 Aralık 2026)

Kullanıcının fiziksel tanılamasında 6459 çerçevenin 6448'i doğrulandı; son 5069 çerçevede yeni malformed/gap/timeout yoktu, kuyruk düşmesi ve yeniden kurma hatası sıfırdı, senkron geçerliydi. `queue_lag_max` üç okumada 3435, 52936 ve 57370 µs görüldü. Bu sayaç açılıştan itibaren **birikimli maksimumdur**; hangi DIAG veya web isteğinin gecikmeye yol açtığını tek başına kanıtlamaz. Önceki hesap RMT callback'inin `micros()` damgasından kuyruktan alma **ve doğrulama sonrasına** kadardı. Dolayısıyla 57 ms bir saat/ofset düzeltmesi değildir; işlemenin bir bölümündeki beklemeyi de içerir. Ayrı fiziksel ölçüm olmadan tamamının kuyrukta geçtiği söylenemez.

Önceki ana döngü kuyruk işleme, 10 ms kontrol güncellemesinde 50 ms'ye kadar `controllerMutex` beklemesi ve bloklayıcı `DIAG`/`STATUS` seri çıktılarını da yürütüyordu; web sunucusu ayrı görevde aynı mutex'i kullanıyor. Bu yollar 50–57 ms aralığını **açıklayabilen yazılım adaylarıdır**, ancak fiziksel olayın tekil nedeni henüz ölçülmedi. RMT callback ve doğrulayıcı değişmeden, kuyruk tüketimi çekirdek 1'de daha yüksek öncelikli ayrı göreve taşındı. Web ve seri işlemleri bu görevi doğrudan bekletmez. Ana döngü kontrol/web panelini sürdürür.

Yeni `DIAG` alanları: `queue_wait_last/max` callback damgasından kuyruktan almaya kadar süre, `validation_work_max` kuyruktan almadan doğrulama sonuna kadar süre, `queued_max` alım anında bekleyen ek çerçeve sayısı, `slow_over_3000` 3000 µs üzerinde bekleyen çerçeve sayısı. Eski `queue_lag_last/max` karşılaştırma için kalır ve doğrulamayı içerir. Maksimumlar açılıştan beri geçerlidir; yeni karşılaştırma için laboratuvar prosedürüyle trafo enerjisi kesilmişken firmware'i yeniden başlatın. Bu sayaçlar yazılımsal damgalardır ve RMT callback'in donanımsal tamamlanmasından önceki ISR gecikmesini ölçmez.

Eski referans 3000 µs üzerindeyse üç kanalın tümü için gate planı reddedilir; timer kurulumu sırasında yaş sınırı aşılırsa yeniden kontrol de alarmı engeller. 3200 µs minimum fiziksel gecikme, 200 µs hazırlık payı, 15 ms senkron timeout ve 120 s izin değişmedi. Yeni firmware fiziksel olarak yüklenip test edilmedi; üç fiziksel gate halen doğrulanmış değildir. Laboratuvarda önce **izin kapalıyken** peş peşe `DIAG` alın; ardından web paneline erişim ve seri `DIAG` sırasında `queue_wait_max`, `validation_work_max`, `queued_max` ile `slow_over_3000` artışlarını karşılaştırın. Sürekli büyük `queue_wait`, Wi-Fi/scheduler/ISR gecikmesini ayrıca incelemeyi gerektirir. Gate izni ancak laboratuvar prosedürünün diğer kontrolleri de uygunsa verilir.
