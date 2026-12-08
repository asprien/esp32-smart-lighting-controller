# İdeal anahtar ve gerçek triyak ayrımı

## İdeal model

`ideal_triyak/faz_030.cir` ile `faz_150.cir` arasındaki beş netlist, PSpice `VSWITCH` ile ideal iki yönlü iletim anahtarını kullanır. `VCTRL` anahtar durumunu belirler; `VGATE` ise yalnızca 100 us zaman referansıdır ve anahtara bağlı fiziksel gate değildir. Bu nedenle ideal sonuçlar BTA06 ya da MOC3052 davranışı olarak yorumlanamaz.

## BTA06-600C modeli

`gercek_triyak/phase_030.cir` ile `phase_150.cir` arasındaki beş netlist, ST `BTA06-600C` alt devresini kullanır. Uç sırası `A, K, G` olup netlistte `XTRIAC VIN VOUT GATE BTA06-600C` şeklinde bağlanmıştır. Pozitif ve negatif yarım periyot için ayrı ideal 100 mA, 100 us gate akım darbeleri bulunur.

Windows PSpice for TI 23.1 arşivinde beş çalışma `JOB CONCLUDED` ile bitmiş, grafikleri ve ana `.out` günlükleri saklanmıştır. Bu arşiv BTA06 üretici modelinin test edildiğini gösterir; gerçek optotriyak, gate direnci, LED akımı, izolasyon, ESP32 çıkış sınırları ve laboratuvar devresi modellenmemiştir.

## RMS raporlama kuralı

İdeal RMS tablosu teorik referanstır. BTA06 için arşivde görüntü ve PSpice Probe ikili `.dat` verisi bulunmasına rağmen dışa aktarılmış, denetlenebilir sayısal RMS ölçümü yoktur. Bu nedenle BTA06 RMS değerleri bilinmiyor olarak tutulur; ideal değerlerle eşit oldukları iddia edilmez.

RMS ölçümü yapılacaksa kararlı durumdan tam sayıda periyot seçin (örneğin 80–120 ms), `V(VOUT)` verisini CSV olarak dışa aktarın ve `sqrt(mean(v^2))` ile hesaplayın. Aynı ölçüm aralığını ideal modelle açıkça belirtin.

## Yeniden çalışma ve sınırlar

PSpice Linux CI testi değildir. Windows'ta PSpice for TI 23.1 kullanın, önce `gercek_triyak/README.md` ve model klasörü yönergelerini izleyin. ST modeli sıcaklık/tolerans, gerçek lamba direnci ve optotriyak davranışını tam temsil etmez; fiziksel doğrulama ayrıca zorunludur.
