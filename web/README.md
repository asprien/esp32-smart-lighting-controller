# Yerel web kontrol paneli — Aşama 4

> **Tarihsel aşama kaydı:** Aşağıdaki donanım hazırlık durumu daha sonraki fiziksel testlerden öncedir. Güncel sonuçlar için [test özetine](../docs/testing.md) bakın.

Panel üç bölgeyi birbirinden bağımsız yönetir. Her kartta OFF/MANUAL/AUTO modu, manuel **RMS gerilim komutu** (%0–100), hedef bağıl aydınlık, anlık bağıl LDR ölçümü, ideal tetikleme açısı ve hesaplanan ideal RMS gerilim gösterilir. Bu değerler lux, ölçülmüş güç veya gerçek enerji tüketimi değildir. Arayüz yalnızca yerel HTTP kullanır; CDN, bulut ve internet bağlantısı yoktur.

## Donanımsız çalıştırma

Proje kökünde:

```bash
bash scripts/run_mock_server.sh
```

Tarayıcıda `http://127.0.0.1:8765/` adresini açın. Mock sunucu her kanal için ayrı değişen sanal LDR değeri üretir ve **firmware ile aynı C++ `FirmwareController`, `ControlService` ve `GateScheduler` sınıflarını** çalıştırır. Sensörü elle değiştirmek için yalnızca mock sunucuda `POST /mock/ldr/{1|2|3}` yoluna `percent=0..100` gönderilebilir. Sunucu Ctrl+C ile durdurulur. API testleri: `bash scripts/check_web.sh`.

## ESP32 erişim noktası

1. `include/WifiSecrets.example.h` dosyasını `include/WifiSecrets.local.h` adına kopyalayın. Yerel dosyada benzersiz bir SSID ve 8–63 karakterlik özel WPA2 parolası belirleyin. `.local.h` Git dışında kalır. Parola yoksa firmware derlenir fakat AP başlamaz.
2. `bash scripts/prepare_web_assets.sh` komutu `web/` dosyalarını Git dışında tutulan `data/` dizinine kopyalar.
3. Donanım hazır olduğunda `pio run -e esp32dev -t upload` ve `pio run -e esp32dev -t uploadfs` komutlarıyla firmware ile LittleFS web dosyalarını karta yükleyin.
4. ESP32'nin oluşturduğu ağa bağlanıp `http://192.168.4.1/` adresini açın. Seri konsol da adresi gösterir.

Varsayılan `esp32dev` hedefi MOCK modundadır; gate GPIO'ları etkin değildir. `esp32dev_hardware_check` gerçek ADC/kesme/zamanlayıcı kodunu derler, fakat `BoardConfig.h` içindeki fiziksel çıkış kilidi varsayılan olarak kapalıdır. Web istemcisinin bağlanması bu kilidi değiştirmez. Fiziksel donanım ve Wi-Fi erişimi henüz kart üzerinde test edilmedi.

## API sözleşmesi

`GET /api/status` üç kanalın ve sistemin JSON durumunu döndürür. Örnek:

```json
{"channels":[{"id":1,"mode":"off","manualPercent":0,"targetPercent":50,"ldrPercent":42,"filteredPercent":41.8,"rmsCommandPercent":0,"phaseAngleDegrees":180,"idealRmsVolts":0,"triggerDelayUs":10000,"triggerRequested":false}],"zeroCrossSynchronized":true,"physicalGateEnabled":false}
```

Gerçek yanıtın `channels` dizisinde daima üç öğe bulunur. `rmsCommandPercent` ideal çıkış RMS geriliminin 24 V kaynak RMS gerilimine oranıdır. `triggerRequested` denetleyicinin tetikleme isteğidir; `physicalGateEnabled` fiziksel çıkış kilidi ve donanım durumunu ayrıca gösterir. `zeroCrossSynchronized` sanal veya gerçek sıfır geçişinin geçerliliğidir. OFF durumunda komut sıfır ve tetikleme isteği yoktur.

`POST /api/channels/{1|2|3}` için `Content-Type: application/x-www-form-urlencoded` kullanılır. Bir veya daha fazla alan gönderilir:

| Alan | Geçerli değerler |
| --- | --- |
| `mode` | `off`, `manual`, `auto` |
| `manualPercent` | 0–100 tam sayı |
| `targetPercent` | 0–100 tam sayı |

Örnek: `curl -X POST -d 'mode=manual&manualPercent=40' http://127.0.0.1:8765/api/channels/1`. Başarıda HTTP 200 ve güncel durum JSON'u döner. Geçersiz kanal veya alan/değer HTTP 400 ile reddedilir; desteklenmeyen içerik tipi HTTP 415 alır. İstekler uygulanmadan önce doğrulanır. Mock ortamda `POST /mock/ldr/2 -d 'percent=90'` ikinci sanal LDR'yi ayarlar; bu yol ESP32'de bulunmaz.

Web sunucusu ESP32'de ayrı FreeRTOS görevinde çalışır. Kontrol durumu kısa süreli mutex ile paylaşılır; sıfır geçiş ve üç gate zamanlayıcı kesmesi ağ görevinden bağımsızdır. Bağlantı koparsa denetleyici son ayarlarla çalışmaya devam eder. Erişim noktasının fiziksel Wi-Fi performansı, web yükleme, LDR kalibrasyonu ve triyak sürücüsünün güvenliği donanım gelince doğrulanacaktır.
