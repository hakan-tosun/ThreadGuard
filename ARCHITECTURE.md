# Modüller arası sözleşme

## Yaşam döngüsü

main sırasıyla log, ölçüm, izleyici ve tamponları hazırlar. init başarısızsa kendi kısmi kaynaklarını geri alır. Önceki modülleri main ters sırada kapatır. Worker dizisi salt okunur. who her zaman sıfır tabanlı dizi indisidir. P1 ve C1 ayrı kimliklerdir. İşçilere Task *, monitor iş parçacığına const Config * gelir. Argümanları serbest bırakmayın.

Başlangıç kapısı bütün thread'ler oluşturulunca açılır. Üretici pause_ms sonrası tamsayı ekler. Tüketici öğeyi çıkarır, kilidi bırakır, pause_ms ile işlem süresini bekler ve varsa hedefe ekler. Milisaniye hassasiyeti için nanosleep seçildi. Normal akışta iki tamponu aynı anda kilitlemeyin.

Süre bitince main durdurma bayrağını ayarlar ve buffers_wake çağırır. Her iki koşulu kendi mutex'i altında broadcast edin. Bekleyenler while içinde koşulu ve stopping() değerini tekrar denetler. Kurtarılamayan hatada worker_error çağırıp kilitleri bırakın. monitor da stopping() izler. main tüm join işlemlerini bitirir, ölçümleri kaydeder ve nesneleri yok eder. Erken durdurulmuş koşu geçersizdir.

## Eşzamanlılık ve izleme

- Her tampona baş, son, öğe sayısı, kapasite ve int dizisi ayırın. Ekleme ve çıkarma sonrası karşı tarafı uyandırın. Kilit altındaki değişiklikle birlikte record_item çağırın.
- Kilidi istemeden WANT, aldıktan hemen sonra HELD, bırakmadan hemen önce RELEASE gönderin. Başarısız isteği CANCEL ile silin. Koşul beklemesinde EMPTY_WAIT veya FULL_WAIT sahibini grafikten düşürür. pthread_cond_wait döndüğünde RESUME sahipliği geri yükler. Boş veya dolu tamponu tek bir kilit sahibine bağlamayın.
- Her gerçekten bloke olan kilit veya koşul beklemesini now_ns farkıyla bir kez record_wait üzerinden bildirin. Kilit çekişmesini trylock ile EBUSY sonucu üzerinden ayırt edin. Çalışma aralığı için uyku bu ölçüme girmez.
- track kendi mutex'i altında sahipleri ve bekleyenleri günceller. monitor kısa aralıklarla tutarlı kopya alır, bekleyen → sahip kenarlarında DFS yapar. Döngüyü bildirmeden önce hâlâ geçerli olduğunu doğrular. Aynı kesintisiz döngü bir olaydır. Kaybolunca yeniden sayılabilir. İzleyici tampon kilidi almaz. Log ve ölçüm kilitlerinden tamponlara veya izleyiciye geri dönmeyin.
- log_event zaman, kimlik ve mesajı tek kayıt olarak yazar. Üretim, tüketim, kilit alma ve bırakma, bekleme, çekişme ve döngü zincirini kaydedin. Dosya hatasını bildirin.

## Deney 3

Yalnız demo açıkken C1 ve C2 başlangıçta bir defa demo_locks çağırır. C1 önce A, C2 önce B alır. İlk kilitlerden sonra iki tarafın hazır olduğunu ayrı bir koordinasyon değişkeniyle doğrulayın. Durdurulabilir ve süre sınırlı bekleyin. İkinci kilidi ters sırada WANT ile isteyin. Örneğin 500 ms süreli pthread_mutex_timedlock ve 10 ms izleme aralığı kullanın. Zaman aşımında CANCEL gönderin. Alınan tüm kilitleri bırakıp normal akışa dönün. Detector sonucu sabit yazmayın. Deney 5'te geri besleme tek başına deadlock kanıtı değildir.

## Ölçüm

metrics_save dosyaya başlık, çalışan başına bir satır ve TOTAL satırı yazar. Önerilen sütunlar:

    id,elapsed_s,produced,consumed,throughput_per_s,wait_count,mean_wait_ms,blocked_ms,deadlocks,deadlocks_per_min

Verim tüm başarılı çıkarma sayısının gerçek çalışma saniyesine bölümüdür. Dönüşüm adımları da sayılır. Bloke süreleri toplamını bekleme sayısına bölerek ortalama alın. Bekleme yoksa sıfır yazın. Toplam bloke süresi eşzamanlı beklemelerden dolayı duvar saatini aşabilir. Kilitlenme sayısı ve dakika başına oranı TOTAL satırında verilir. CPU isteğe bağlıdır. Terminale özet yazın.
