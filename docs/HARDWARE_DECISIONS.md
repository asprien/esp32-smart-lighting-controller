# Fiziksel donanım kararları ve açık doğrulamalar

> **Tarihsel aşama kaydı:** Güncel RMT, lamba ve gate dayanıklılık sonuçları [test özetindedir](testing.md).

ESP32 DevKit V1 / WROOM-32 için LDR girişleri GPIO32/33/34 (ADC1), BC337–MOC3052M–BTA06-600TW sürücü girişleri GPIO25/26/23 ve H11AA1 çıkışı GPIO27 olarak eşlendi. Üç 24 V / 10 W halojen lamba, izole 24 V AC / 50 Hz / 50 VA trafo üzerinden beslenecek. Bu eşleme ve yapılan enerjisiz testler [entegrasyon raporunda](DONANIM_ENTEGRASYONU.md) kayıtlıdır.

Fiziksel gate çıkış izni `false` kalır. 1 Aralık'ta kullanıcı gerçek AC sıfır geçiş algılama ve AC kesintisinde senkron kaybı/toparlanması testlerini PASS olarak bildirdi; ayrıntılar [gate zamanlaması test raporunda](GATE_TIMING_TEST.md) kayıtlıdır. Gate darbe zamanlaması ve lamba testleri beklemededir. H11AA1 çıkışı sıfır geçiş çevresinde HIGH darbe üretir; yükselen kenarın gerçek sıfır geçişe göre gecikmesi ölçülmeden faz ofseti kalibre edilmiş sayılmaz. LDR bölücü polaritesi ve ADC uç değerleri de fiziksel ölçümle kalibre edilmelidir.
