# ST BTA06 model paketi

`gercek_triyak/phase_*.cir` netlistleri ST'nin `st_standard_snubberless_triacs.lib` paketindeki `BTA06-600C A K G` alt devresini kullanır. Netlistteki göreli yol:

```text
../modeller/bta06/st_standard_snubberless_triacs.lib
```

ST'nin `.lib`, `.olb`, `.ind` ve eşlik eden PDF dosyalarının yeniden dağıtım lisansı bu depoda doğrulanmamıştır. Bu nedenle dosyalar yerel çalışma alanında tutulur ve `.gitignore` ile GitHub'a dahil edilmez.

Temiz bir çalışma kopyasında, paketi STMicroelectronics'in BTA06 ürün/model indirme sayfasından edinip bu klasöre aşağıdaki adlarla yerleştirin:

- `st_standard_snubberless_triacs.lib`
- `st_standard_snubberless_triacs.olb` (yalnızca şematik sembol gerektiğinde)

Netlist simülasyonu için `.lib` yeterlidir. Şematikte sembol kullanılacaksa uç sırasını `A, K, G` olarak kontrol edin. Kütüphaneyi PSpice profile hem global hem `.LIB` satırıyla ikinci kez eklemeyin.
