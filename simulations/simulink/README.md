# Üç Bölgeli Aydınlatma Simulink Modeli

`three_zone_lighting.slx` üç ayrı `Channel_1`, `Channel_2` ve `Channel_3` alt sistemi içerir. MATLAB R2026a ve Simulink 26.1 ile hazırlanmıştır. Simscape, donanım veya ESP32 bağlantısı gerekmez.

## Çalıştırma

Proje kökünden MATLAB'da:

```matlab
addpath('simulations/simulink')
build_model()  % .slx dosyasını yeniden üretir
run_demo()     % örnek simülasyonu çalıştırır ve çıktıları üretir
test_model()   % otomatik senaryoları denetler
```

`run_simulation(ambient,mode,manual,target,true)` doğrudan kullanılabilir. Girişler üç bölgeli vektör veya her satırında dört değer bulunan `3x4` matristir. Matris sütunları `t=0`, `t=1.9999`, `t=2` ve `t=4` saniyeye karşılık gelir; ikinci ve üçüncü sütunlar çevre ışığı adımını belirler. `mode`: `0=OFF`, `1=MANUAL`, `2=AUTO`. `manual` ve `target` değerleri 0–1 arası bağıl komutlardır. Sonuçlar `sonuclar/scenario_results.csv` ve `sonuclar/three_zone_response.png` konumuna yazılır.

## Model ve sınırlar

Her kanal 24 V RMS, 50 Hz ideal sinüs kaynağını 57,6 Ω dirençsel yüke faz açısıyla uygular. Komut istenen **RMS gerilim oranıdır**; güç oranı değildir. Açı, `V_rms/24 = sqrt(1 - α/π + sin(2α)/(2π))` bağıntısının ters tablosundan bulunur. Güç `P = V_rms²/57,6` ile belirlenir. Anahtar, her yarım periyotta faz açı eşiğini geçince iletir; 180°'de kapalıdır.

LDR gözlemi basitleştirilmiş bağıl ölçektir: `ortam + lampSensorGain × normalize güç`. Önceki örnek güç değeri geri beslenerek cebirsel çevrim önlenir. İlk dereceden filtre, ölü bant, AUTO kazancı ve komut eğim sınırı `model_parameters.m` içinden ayarlanabilir. Ayrık gecikme sayesinde ilk örnekte bütün komutlar sıfırdır; OFF geçişi çıkış komutunu hemen sıfırlar. Bunlar kalibre edilmiş lux veya fiziksel lamba parlaklığı modeli değildir.

Bu ideal anahtar eşdeğeri, PSpice arşivindeki gerçek BTA06-600C üretici modeliyle aynı değildir; optotriyak veya gate sürücüsü davranışını doğrulamaz.
