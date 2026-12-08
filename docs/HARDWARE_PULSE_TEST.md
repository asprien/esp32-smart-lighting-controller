# AC enerjisiz MCPWM darbe deneyi

**Durum:** Yalnızca derleme ve yerel plan testleri doğrulandı. GPIO25/26/23
fiziksel darbe genişliği, fazı, üç kanal eşzamanlılığı ve Wi-Fi yükü altında
kararlılığı henüz ölçülmedi. `final_hardware` bu deneyle değiştirilmedi;
bildirilen CH2 156–158 µs arızası onun için açık kalır.

## Karar ve kaynaklar

Eski yöntemde gate HIGH yazılımla başlatılıyor ve GPTimer ISR tarafından LOW
yapılıyordu. Bildirilen `off_alarm_late=86 us` bu bitiş yolunun 150 µs sınırını
koruyamadığını gösteriyor. Yeni deneyde MCPWM üç ayrı 1 MHz timer, üç
operator ve kanal başına iki comparator kullanır. İlk comparator HIGH, 100
tick sonraki ikinci comparator LOW üretir. Her timerın FULL olayı, kendi HIGH
karşılaştırmasından 150 tick sonra LOW yazar ve tek çevrimi durdurur. Böylece
hedef bitiş ve 150 µs yedek bitiş ISR çalışmasını beklemez. OFF/DISABLE ve
hatada yazılım ayrıca sürekli LOW zorlaması uygular.

Yerel ESP32 tanımında iki MCPWM grubu, grup başına üç timer/üç operator ve
operator başına iki comparator; ayrı RMT çevre biriminde sekiz kanal bulunur.
Deney bir MCPWM grubu ve GPIO27 üzerinde bir RMT RX kanalı ayırır. RMT RX
donanımı etkin, alım sürekli yeniden kurulmaktadır. AC kapalı olduğundan
gerçek çerçeve doğrulaması bu hedefte yapılmaz; herhangi bir RMT çerçevesi
görülürse test kapanır ve yeniden başlatılmadan TEST reddedilir. Önceki
`final_hardware` RMT doğrulayıcısı,
kontrol algoritması, kalibrasyon ve web paneli değişmemiştir.

RMT TX alternatifi 100 µs HIGH + LOW sembolünü donanımda bitirebilir ve RMT RX
ile kanal sayısı açısından sığar. Ancak IDF 5.x `rmt_transmit()` işlemi ISR
kuyruğuna koyar; çağrı dönüşü donanım çıkışının başladığını göstermez. Bekleyen
işin bayat referanstan sonra başlamasını önlemek ek iptal/eşzamanlama yolu
gerektirir. MCPWM'de TX işi kuyruğu yoktur; yazılım referans olayını zaman
damgasıyla denetler ve comparator eşiklerini doğrudan donanıma yazar.

## Kilit ve sınırlar

- Açılışta üç GPIO LOW; `TEST` komutu verilmeden fiziksel çıkış izni yok.
- `TEST` süresi 1–10 saniye; 0 gecikme o kanalı OFF tutar.
- Dolu olay kuyruğu, 500 µs üstü yazılımsal referans gecikmesi, eksik
  referans (>15 ms), geçmiş tetikleme, kurulum hatası ve süre aşımında
  oturum kapanır. Tek kullanımlık çevrim gelecekte yeniden darbe üretmez.
- Minimum gecikme 3200 µs; 100 µs hedef, 150 µs kabul sınırı korunur.
- Referans tamamen yazılımsal 100 Hz'dir. Gerçek AC sıfırı veya H11AA1
  ofseti bu deneyle ölçülmez. Trafo prizden çekili kalmalıdır.
- `TEST` seçili kanalları kısa süre açabilir. MOC sürücüleri bağlıysa
  üç optokuplör girişi darbe alır; AC sekonder devre enerjisiz olmalıdır.

## Derleme, yükleme ve seri komutlar

Bu değişiklik için firmware **yüklenmedi**. Laboratuvar görevlisi AC enerjinin
kesik olduğunu ve çıkışlarda güvenli başlangıç LOW durumunu doğruladıktan sonra:

```bash
pio run -e hardware_pulse_test
pio run -e hardware_pulse_test -t upload
pio device monitor -b 115200
```

Seri terminalde `HELP`, `STATUS` ve aşağıdaki örnekler kullanılabilir:

```text
TEST 3200 5000 7500 5
TEST 5000 5000 5000 5
TEST 0 5000 0 5
DISABLE
STATUS
```

`TEST` sonrası 5 saniyelik sınır otomatik kapanır. `DISABLE` veya `OFF`
komutu oturumu kilitler. Seri `STATUS` yalnızca yazılım ve kaynak durumunu
gösterir; fiziksel darbe genişliği için PASS kanıtı değildir.

## Tek kanallı osiloskop ve Wi-Fi yükü

1. Trafo prizden çekiliyken ESP32 USB beslemesiyle başlatılsın. `STATUS`
   kilitli durumu göstermeli; sırayla GPIO25/26/23 LOW ölçülsün.
2. Prob toprak ucu ESP32 GND'ye bağlansın. Tek seferde bir GPIO ölçülsün.
   `TEST 5000 5000 5000 5` altında her pin için HIGH genişliği ve 10 ms
   tekrar aralığı ayrı ayrı kaydedilsin. Fiziksel HIGH 150 µs'yi aşarsa
   deneme FAIL; firmware tekrar etkinleştirilmesin.
3. `TEST 3200 5000 7500 5` ile her kanal ayrı ölçülsün. Ölçülen gecikme,
   yazılımsal referansa göre osiloskopta tek probla doğrudan kıyaslanamaz;
   seri kurulum gecikmesi sadece dolaylı tanıdır. Kanallar arası mutlak
   kayma için iki kanallı osiloskop veya mantık analizörü gerekir.
4. Wi-Fi AP başarıyla açıldıysa seri çıktıda gösterilen `/load` adresine
   bağlı bir istemciden tekrar tekrar HTTP GET gönderilsin; aynı kapsamda
   üç kanal testi ve `STATUS` tekrarlansın. En yüksek fiziksel HIGH,
   eksik/fazladan darbe, kapanma ve kilit durumu kaydedilsin. Erişim
   bilgileri seri çıktıya yazdırılmaz.
5. Aktif çevrimde `DISABLE`, sonra süre sonu ve USB yeniden başlatma
   denenerek LOW durumu her pin için doğrulansın. Yazılım referansının
   durması/hata durumunda `CLOSED` ve LOW ayrıca doğrulansın.

Herhangi bir PASS kararı için üç kanalda ölçülmüş en yüksek HIGH <=150 µs,
100 µs hedef etrafındaki dağılım, beklenen tek darbe/10 ms, LOW kapanış,
eşzamanlı çalışma ve Wi-Fi yükü kayıtları gerekir. Başarılı AC enerjisiz
deneyden sonra MCPWM yolunun gerçek RMT doğrulamalı final hedefe taşınması
ayrı değişiklik ve fiziksel kabul testidir.
