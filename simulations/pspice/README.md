# PSpice arşiv rehberi

Bu klasör PSpice for TI 23.1 ile Windows'ta elde edilen arşiv çalışmalarını ve tekrar çalıştırılabilir netlistleri içerir. Netlistteki parametreler iki modelde de 24 V RMS, 50 Hz ve 57,6 ohm olarak korunmuştur.

```text
pspice/
├── ideal_triyak/                 VSWITCH ideal anahtar modeli
│   └── sonuclar/{grafikler,pspice_ciktilari}
├── gercek_triyak/                BTA06-600C üretici modeli
│   └── sonuclar/{grafikler,pspice_ciktilari}
└── modeller/bta06/               yerel, lisans-kısıtlı ST paketi
```

`ideal_triyak/faz_*.cir` dosyaları ideal iletim durumunu modelleyen `VSWITCH` devreleridir; gate dalga şekli yalnızca zaman referansıdır. Gerçek triyak davranışı için kullanılmamalıdır.

`gercek_triyak/phase_*.cir` dosyalarının `.LIB` satırı göreli olarak `../modeller/bta06/st_standard_snubberless_triacs.lib` yolunu kullanır. Netlistler PSpice çalışma dizininden bağımsız açılacak şekilde bu yapıya göre düzenlenmiştir. Üretici paketi yoksa önce `modeller/bta06/README.md` içindeki edinme adımlarını uygulayın.

Grafikler ve birincil `.out` dosyaları Windows arşiv çıktılarıdır. `*.out.1` dosyaları başarısız denemeleri, `.json`/`.mif` dosyaları ise eski makineye ait mutlak yolları içerebilir; bunların tamamı yerelde tutulur ve Git dışındadır. PSpice yeniden çalıştırma yalnızca desteklenen Windows ortamında yapılmalıdır.
