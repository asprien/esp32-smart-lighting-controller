# BTA06-600C ile gerçek triyak modeli

Bu dizin 30°, 60°, 90°, 120° ve 150° için BTA06-600C PSpice netlistlerini barındırır. Her devrede 24 V RMS / 50 Hz kaynak, 57,6 ohm yük ve ST üretici modeli vardır. `IGPOS` ve `IGNEG`, MT1/K'ye göre iki polaritede 100 mA, 100 us ideal gate akım darbeleri üretir.

## Arşiv sonucu

PSpice for TI 23.1 altında Windows'ta alınan beş birincil `.out` günlüğü `JOB CONCLUDED` ile tamamlanmış; her açı için bir PNG grafik ve Probe arşivi saklanmıştır. Bu nedenle bu netlistler arşivlenmiş PSpice deneyleri olarak raporlanabilir. Linux üzerinde bu çalışmada yeniden çalıştırılmamıştır.

`phase_090.out.1`, modelin birden fazla yüklenmesiyle ilgili başarısız önceki denemedir; birincil `phase_090.out` başarılı kayıttır. Benzer şekilde ideal modeldeki `faz_090.out.1` Probe sözdizimi denemesidir. Bu dosyalar yerel iz için korunur, Git'e alınmaz.

## Çalıştırma

1. `../modeller/bta06/README.md` yönergesine göre ST `.lib` dosyasını yerel olarak edinin.
2. PSpice for TI 23.1'de `phase_090.cir` ile başlayın.
3. `.LIB "../modeller/bta06/st_standard_snubberless_triacs.lib"` göreli yolunun netlist çalışma dizininden doğru çözüldüğünü denetleyin.
4. `V(VIN)`, `V(VOUT)`, `I(VSENSE)` ve gate akımlarını inceleyin. ST modeli için en büyük transient adımı 20 us veya daha küçük olmalıdır; netlistler 20 us kullanır.
5. RMS gerekiyorsa 80–120 ms gibi tam periyotlu kararlı bir aralıkta `V(VOUT)` verisini CSV olarak dışa aktarın. Şu anki arşivde bu sayısal dışa aktarma bulunmadığından RMS değeri raporlanmaz.

## Kapsam sınırı

BTA06 üretici modeli test edilmiştir, fakat gerçek optotriyak sürücüsü henüz doğrulanmamıştır. Optotriyak modeli, gate direnci, LED akımı, izolasyon, ESP32 GPIO sınırları, trafonun empedansı ve sıcaklık etkileri bu netlistlerde yoktur. Sonuçlar fiziksel devre kabul testi yerine geçmez.
