# İşletim Sistemleri • Üretici ve tüketici simülasyonu

Bu sürümde ortak başlıklar, yapılandırma, iş parçacığı yönetimi ve deney otomasyonu hazır. Kişi 1 ve 2'nin altı kaynak dosyası eklenince make gerçek simulator hedefini seçer. Şimdilik make yalnız configcheck ve lifecycle test araçlarını oluşturur. lifecycle ölçüm yapmaz.

## İlk çalışma

Linux veya WSL Ubuntu içinde GCC, Make ve GNU coreutils ile proje kökünde çalışın.

```sh
make
make test
./configcheck configs/example.txt
```

İlk çıktı satırı A kapasitesi, B kapasitesi, saniye ve çalışan sayısıdır. Diğer satırlarda kimlik, giriş, çıkış ve ms bulunur. A için 0, B için 1, bağlantı yoksa -1 kullanılır. Negatif testlerin hata mesajları beklenir. GitHub Actions etkinse push ve PR sonrasında Linux iş akışını kontrol edin. Testler ayrıştırıcıyı ve taklit modüllerle kapanışı sınar.

## Ekip modülleri tamamlanınca

```sh
make clean
make
make test
./simulator configs/example.txt example.log example.csv
make experiments
```

Çıktılar için yeni ve farklı yollar kullanın. Beş adet 60 saniyelik deney results altında her çalıştırmada ayrı dizine yazılır. Deney 3 otomatik olarak --demo alır. 75 saniyelik dış sınır yalnız takılma durumunda deneyi başarısız saymak içindir. Bir deney başarısız olursa betik durur. Gerçek ölçümler ve rapor henüz yok.

## Biçim

configs/example.txt yönergedeki örnektir. A[22], B[12] kapasiteleri, t:20 toplam saniyeyi, P1:2 aralığı milisaniyeyi belirtir. P1>A üretir, A>C1 tüketir, B>C3>A dönüştürür. // ile yorum eklenebilir. Pozitif değer kullanın. Uygulama sınırları 3–128 çalışan, tampon başına bir milyon öğe, en çok 24 saat ve 1–999999999 arası kimlik numarasıdır. En az bir üretici ve bir tüketici gerekir.

Önce AGENTS.md ve ARCHITECTURE.md dosyalarını okuyun. CHECKLIST.md teslimden önce birlikte gözden geçirilecek.
