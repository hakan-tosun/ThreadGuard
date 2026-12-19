# ThreadGuard

Sınırlı tamponlar, POSIX iş parçacıkları, kilitlenme izleme ve performans analizi.

## İlk çalışma

Linux veya WSL Ubuntu içinde GCC, Make ve GNU coreutils ile proje kökünde çalışın.

```sh
make
make test
./configcheck configs/example.txt
```

İlk çıktı satırı A kapasitesi, B kapasitesi, saniye ve çalışan sayısıdır. Diğer satırlarda kimlik, giriş, çıkış ve ms bulunur. A için 0, B için 1, bağlantı yoksa -1 kullanılır. Negatif testlerin hata mesajları beklenir. GitHub Actions etkinse push ve PR sonrasında Linux iş akışını kontrol edin. Testler ayrıştırıcıyı ve taklit modüllerle kapanışı sınar.

## Simülasyon ve deneyler

```sh
make clean
make
make test
./simulator configs/example.txt example.log example.csv
make experiments
```

Çıktılar için yeni ve farklı yollar kullanın. Beş adet 60 saniyelik deney results altında her çalıştırmada ayrı dizine yazılır. Deney 3 otomatik olarak --demo alır. 75 saniyelik dış sınır yalnız takılma durumunda deneyi başarısız saymak içindir. Bir deney başarısız olursa betik durur. Ölçüm sırasında günlükler /tmp altında tutulur, ardından sonuç dizinine kopyalanır.

## Biçim

configs/example.txt yönergedeki örnektir. A[22], B[12] kapasiteleri, t:20 toplam saniyeyi, P1:2 aralığı milisaniyeyi belirtir. P1>A üretir, A>C1 tüketir, B>C3>A dönüştürür. // ile yorum eklenebilir. Pozitif değer kullanın. Uygulama sınırları 3–128 çalışan, tampon başına bir milyon öğe, en çok 24 saat ve 1–999999999 arası kimlik numarasıdır. En az bir üretici ve bir tüketici gerekir.make test ayrıca iki modül test grubunu ve beş kısa entegrasyon koşusunu çalıştırır. Valgrind yüklüyse bash scripts/verify.sh bellek kontrolü ve beş deney, bash scripts/compare.sh günlük konumu karşılaştırması ve Helgrind testi yapar.

Rapor docs/REPORT.pdf, ölçümler ve terminal çıktısı docs/deneyler altında bulunur.
