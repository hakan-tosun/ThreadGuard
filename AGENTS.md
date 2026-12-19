# Ekip çalışma kuralları

Önce ARCHITECTURE.md ve src/*.h dosyalarını oku. Ortak prototipleri habersiz değiştirme. C11 ve POSIX pthread kullan. Yorumları Türkçe yaz. Hata yollarını test et. Kendi modülün için ayrı test ekle. Başka üyenin dosyasını sessizce değiştirme.

## Kişi 1 • feature/thread-system

src/buffer.c, producer.c, consumer.c dosyalarını oluştur. Her tampon için ayrı FIFO, mutex ve iki koşul değişkeni kullan. Tam, boş, dönüşüm, aynı anda çoklu erişim ve beklerken kapanış testlerini yaz. Deney 3 kilitlerini buffer.c içinde yönet. Kişi 2 ile track olaylarının sırasını doğrula.

## Kişi 2 • feature/deadlock-metrics

src/deadlock.c, metrics.c, logger.c dosyalarını oluştur. Bekleme grafiği ve DFS, çekişme, bloke süreleri, CSV ve eşzamanlı loglamayı gerçekleştir. Döngü, döngüsüz bekleme ve aynı döngünün tekrar sayılmaması için test ekle.

## Kişi 3 • feature/config-integration

Ortak başlıklar, config.c, main.c, configs, Makefile, betikler, CI ve entegrasyon testlerini yönet. tests/doubles.c yalnız yaşam döngüsü testi içindir. Gerçek çalıştırmaya bağlama.

Her üye kendi hesabından kendi katkısını commit etsin. Birleştirmeden önce değişiklikleri ve test çıktılarını ekipçe inceleyin.
