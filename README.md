# ThreadGuard

Sakarya Üniversitesi · İşletim Sistemleri · 2026–2027 Güz · 1. Öğretim A Grubu

ThreadGuard, C11 ve POSIX iş parçacıklarıyla sınırlı FIFO tamponları üzerinde üretim ve tüketimi simüle eder. Bekleme grafiğinde kilit döngülerini arar ve her çalışanın performansını CSV dosyasına kaydeder.

**Ekip** — Hakan Tosun, Mehmet Çayan Çelebi, Amin Alazov

[Teknik rapor](docs/REPORT.pdf) · [Terminal çıktısı](docs/deneyler/terminal.txt) · [Ölçümler](docs/deneyler/) · [Mimari](ARCHITECTURE.md)

## Derleme ve ilk çalıştırma

Linux veya WSL Ubuntu üzerinde GCC, GNU Make, POSIX pthread, GNU coreutils, awk ve sed gerekir. ZIP kullandıysanız önce Makefile bulunan dizine girin.

```sh
make
./simulator configs/example.txt example.log example.csv
```

Örnek 20 saniye çalışır. İlk argüman yapılandırma, ikincisi olay günlüğü, üçüncüsü ölçüm dosyasıdır. Çıktılar için farklı ve yeni dosya adları seçin. Terminalde çalışma sonunda özet görünür.

## Deneyler

```sh
make experiments
```

Beş deney sırayla yaklaşık beş dakika sürer. Her çalıştırma için `results/run-*` altında ayrı bir dizin açılır. Günlükler önce Linux geçici dizinine yazılır ve ölçüm bitince sonuç dizinine kopyalanır. Her koşu için dış zaman sınırı 75 saniyedir.

| Deney | Üretici | Tüketici | Tampon | Amaç |
| --- | --- | --- | --- | --- |
| 1 | 2 × 10 ms | 2 × 10 ms | A 6 | Düşük yük |
| 2 | 10 × 10 ms | 10 × 10 ms | A 20 | Yüksek yük |
| 3 | 4 × 10 ms | 5 × 10 ms | A 5, B 5 | Kilitlenme ve toparlanma |
| 4 | 4 × 50 ms | 10 × 10 ms | A 5 | Üretim darboğazı |
| 5 | 2 × 100 ms | 10 × 10 ms | A 5, B 5 | Döngüsel veri akışı |

Üçüncü deneyi tek başına çalıştırmak için aşağıdaki komutu kullanın.

```sh
./simulator configs/experiment3.txt demo.log demo.csv --demo
```

C1 ve C2 ilk kilitlerini aldıktan sonra birbirlerinin kilitlerini ister. İzleyici döngüyü bildirir. İkinci kilit isteğindeki 500 ms sınırı çalışanların kilitlerini bırakıp devam etmesini sağlar. Beşinci deneyde veri iki yönde dolaşır ve demo etkinleşmez.

## Ölçümler

CSV her çalışan için bir satır ve bir TOTAL satırı içerir. Verim, başarılı çıkarma sayısının geçen saniyeye bölümüdür. Aktarılan bir öğe birden fazla kez sayılabilir. Ortalama bekleme, toplam bloke süresinin bekleme sayısına bölümüdür. Birden çok çalışan aynı anda bekleyebildiği için toplam bloke süresi deney süresini aşabilir. Kilitlenme sayısı ve dakika başına sıklık TOTAL satırındadır.

## Yapılandırma

[Örnek dosyada](configs/example.txt) `A[22]` tampon kapasitesini, `t:20` toplam saniyeyi, `P1:2` aralığı milisaniye cinsinden belirtir. Milisaniyelik gecikmeler için nanosleep kullanılır. `P1>A` üretir, `A>C1` tüketir, `B>C3>A` öğeyi B’den A’ya aktarır. Satır sonuna `//` ile yorum eklenebilir.

En az bir üretici ve bir tüketici içeren 3–128 çalışan tanımlayın. Kapasite en fazla bir milyon öğe, süre en fazla 24 saat olabilir. Kimlik numaraları 1 ile 999999999 arasındadır.

## Testler ve temizlik

- `make test` ayrıştırıcıyı, kontrollü kapanışı, iki modül grubunu ve gerçek simülatörle beş kısa koşuyu sınar. Hatalı girdileri sınayan testlerde ret mesajları beklenir.
- `make configcheck && ./configcheck configs/example.txt` dosyayı simülasyonsuz doğrular. Tampon indisleri A için 0, B için 1, olmayan bağlantı için -1 değerini alır.
- `bash scripts/verify.sh` Valgrind Memcheck kontrolünü ve beş tam deneyi çalıştırır.
- `bash scripts/compare.sh` WSL altında Windows dizininden çalıştırıldığında günlük konumlarını karşılaştırır ve Helgrind kontrolü yapar. Bu ve önceki betik Valgrind gerektirir.
- `make clean` derlenmiş programları kaldırır. Deney kayıtları korunur.
