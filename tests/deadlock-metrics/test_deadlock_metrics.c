#include "common.h"
#include "deadlock.h"
#include "logger.h"
#include "metrics.h"

#include <assert.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* main.c yerine yalnız bu test ikilisinde kullanılan taklit yardımcı işlevler.
 * tests/doubles.c dosyasına bağlanmaz. */
static atomic_bool test_stop;
static atomic_bool test_failed;

bool stopping(void) { return atomic_load(&test_stop); }
void request_stop(void) { atomic_store(&test_stop, true); }
void worker_error(void) { atomic_store(&test_failed, true); }

uint64_t now_ns(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) {
        return 0;
    }
    return (uint64_t)t.tv_sec * 1000000000ULL + (uint64_t)t.tv_nsec;
}

bool pause_ms(unsigned ms) {
    uint64_t end = now_ns() + (uint64_t)ms * 1000000ULL;
    while (!stopping()) {
        uint64_t n = now_ns();
        if (n >= end) return !stopping();
        uint64_t left = end - n;
        struct timespec delay = {0, left > 10000000ULL ? 10000000L : (long)left};
        if (nanosleep(&delay, NULL) != 0 && errno != EINTR) {
            return false;
        }
    }
    return false;
}

static void sleep_ms_unconditional(unsigned ms) {
    struct timespec delay = {(time_t)(ms / 1000U), (long)(ms % 1000U) * 1000000L};
    nanosleep(&delay, NULL);
}

static Config make_test_config(void) {
    Config cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.capacity[A] = 5;
    cfg.capacity[B] = 5;
    cfg.seconds = 5;
    cfg.count = 3;

    snprintf(cfg.workers[0].id, sizeof(cfg.workers[0].id), "P1");
    cfg.workers[0].input = NONE;
    cfg.workers[0].output = A;
    cfg.workers[0].ms = 10;

    snprintf(cfg.workers[1].id, sizeof(cfg.workers[1].id), "C1");
    cfg.workers[1].input = A;
    cfg.workers[1].output = B;
    cfg.workers[1].ms = 10;

    snprintf(cfg.workers[2].id, sizeof(cfg.workers[2].id), "C2");
    cfg.workers[2].input = B;
    cfg.workers[2].output = A;
    cfg.workers[2].ms = 10;

    return cfg;
}

static bool file_contains(const char *path, const char *needle) {
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    char line[512];
    bool found = false;
    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, needle) != NULL) {
            found = true;
            break;
        }
    }
    fclose(fp);
    return found;
}

static size_t count_lines(const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    char line[512];
    size_t lines = 0;
    while (fgets(line, sizeof(line), fp)) {
        lines++;
    }
    fclose(fp);
    return lines;
}

static uint64_t read_total_deadlocks(const char *csv_path) {
    FILE *fp = fopen(csv_path, "r");
    assert(fp != NULL);
    char line[512];
    uint64_t dl = 0;
    bool found = false;
    while (fgets(line, sizeof(line), fp)) {
        if (strncmp(line, "TOTAL,", 6) == 0) {
            char id[32];
            double elapsed_s, tp, mean_w, blk, dl_per_min;
            unsigned long long prod, cons, waits, dlocks;
            int n = sscanf(line,
                           "%31[^,],%lf,%llu,%llu,%lf,%llu,%lf,%lf,%llu,%lf",
                           id, &elapsed_s, &prod, &cons, &tp,
                           &waits, &mean_w, &blk, &dlocks, &dl_per_min);
            assert(n == 10);
            dl = (uint64_t)dlocks;
            found = true;
            break;
        }
    }
    fclose(fp);
    assert(found);
    return dl;
}

static void start_monitor(const Config *cfg, pthread_t *tid) {
    atomic_store(&test_stop, false);
    atomic_store(&test_failed, false);
    int rc = pthread_create(tid, NULL, monitor, (void *)cfg);
    assert(rc == 0);
}

static void stop_monitor(pthread_t tid) {
    request_stop();
    int rc = pthread_join(tid, NULL);
    assert(rc == 0);
}

static void test_acyclic_contention(const char *log_path, const char *csv_path) {
    Config cfg = make_test_config();
    assert(logger_init(log_path));
    assert(metrics_init(&cfg));
    assert(detector_init(&cfg));

    pthread_t mon;
    start_monitor(&cfg, &mon);

    /* C1 (1) A'yı tutar, C2 (2) A'yı bekler: döngüsüz çekişme. */
    track(1, A, WANT);
    track(1, A, HELD);
    track(2, A, WANT);
    sleep_ms_unconditional(40);
    track(1, A, RELEASE);
    track(2, A, HELD);
    track(2, A, RELEASE);

    stop_monitor(mon);
    assert(metrics_save(csv_path, 1000000000ULL));
    assert(read_total_deadlocks(csv_path) == 0);

    detector_destroy();
    metrics_destroy();
    logger_destroy();

    assert(file_contains(log_path, "Kaynak"));
    puts("[OK] test_acyclic_contention");
}

static void test_condition_waits(const char *log_path, const char *csv_path) {
    Config cfg = make_test_config();
    assert(logger_init(log_path));
    assert(metrics_init(&cfg));
    assert(detector_init(&cfg));

    pthread_t mon;
    start_monitor(&cfg, &mon);

    /* EMPTY_WAIT: sahip grafikten düşer; P1 kilidi alır, bırakır; C1 RESUME ile geri alır. */
    track(1, A, WANT);
    track(1, A, HELD);
    track(1, A, EMPTY_WAIT);
    track(0, A, WANT);
    track(0, A, HELD);
    sleep_ms_unconditional(35);
    track(0, A, RELEASE);
    track(1, A, RESUME);
    track(1, A, RELEASE);

    /* FULL_WAIT: benzer şekilde false positive üretmemeli. */
    track(0, B, WANT);
    track(0, B, HELD);
    track(0, B, FULL_WAIT);
    track(2, B, WANT);
    track(2, B, HELD);
    sleep_ms_unconditional(35);
    track(2, B, RELEASE);
    track(0, B, RESUME);
    track(0, B, RELEASE);

    stop_monitor(mon);
    assert(metrics_save(csv_path, 1000000000ULL));
    assert(read_total_deadlocks(csv_path) == 0);

    detector_destroy();
    metrics_destroy();
    logger_destroy();

    puts("[OK] test_condition_waits");
}

static void test_cycle_dedup_and_recurrence(const char *log_path, const char *csv_path) {
    Config cfg = make_test_config();
    assert(logger_init(log_path));
    assert(metrics_init(&cfg));
    assert(detector_init(&cfg));

    pthread_t mon;
    start_monitor(&cfg, &mon);

    /* 1. döngü: C1 (1) -> [B] -> C2 (2) -> [A] -> C1 (1) */
    track(1, A, WANT);
    track(1, A, HELD);
    track(2, B, WANT);
    track(2, B, HELD);
    track(1, B, WANT);
    track(2, A, WANT);

    /* Aynı döngü birden fazla 10 ms turu boyunca sürer: tek olay sayılmalı. */
    sleep_ms_unconditional(80);

    /* Döngüyü çöz: CANCEL ile beklemeden vazgeç ve kilitleri bırak. */
    track(1, B, CANCEL);
    track(2, A, CANCEL);
    track(1, A, RELEASE);
    track(2, B, RELEASE);

    /* İzleyicinin çözülme durumunu görmesini bekle. */
    sleep_ms_unconditional(40);

    /* 2. döngü: ters sırayla oluştur (farklı başlangıç sırası / yeniden oluşum). */
    track(2, A, WANT);
    track(2, A, HELD);
    track(1, B, WANT);
    track(1, B, HELD);
    track(2, B, WANT);
    track(1, A, WANT);

    sleep_ms_unconditional(50);

    /* Temizle. */
    track(2, B, CANCEL);
    track(1, A, CANCEL);
    track(2, A, RELEASE);
    track(1, B, RELEASE);

    stop_monitor(mon);
    assert(metrics_save(csv_path, 2000000000ULL));
    assert(read_total_deadlocks(csv_path) == 2);

    detector_destroy();
    metrics_destroy();
    logger_destroy();

    assert(file_contains(log_path, "DEADLOCK"));
    assert(file_contains(log_path, "C1"));
    assert(file_contains(log_path, "C2"));
    assert(file_contains(log_path, "[A]"));
    assert(file_contains(log_path, "[B]"));
    puts("[OK] test_cycle_dedup_and_recurrence");
}

static void test_timeout_cancel_no_deadlock(const char *log_path, const char *csv_path) {
    Config cfg = make_test_config();
    assert(logger_init(log_path));
    assert(metrics_init(&cfg));
    assert(detector_init(&cfg));

    pthread_t mon;
    start_monitor(&cfg, &mon);

    /* C1 A'yı alır, C2 B'yi alır; C1 B'yi ister ama zaman aşımı ile CANCEL eder. */
    track(1, A, WANT);
    track(1, A, HELD);
    track(2, B, WANT);
    track(2, B, HELD);
    track(1, B, WANT);
    track(1, B, CANCEL);
    track(2, A, WANT);
    sleep_ms_unconditional(40);
    track(2, A, CANCEL);
    track(1, A, RELEASE);
    track(2, B, RELEASE);

    stop_monitor(mon);
    assert(metrics_save(csv_path, 1000000000ULL));
    assert(read_total_deadlocks(csv_path) == 0);

    detector_destroy();
    metrics_destroy();
    logger_destroy();

    puts("[OK] test_timeout_cancel_no_deadlock");
}

static void test_metrics_known_values_and_zero_denom(const char *csv_path, const char *zero_csv_path) {
    Config cfg = make_test_config();
    assert(metrics_init(&cfg));

    /* P1 (0): 10 üretim, 0 tüketim, 0 bekleme (sıfır payda kontrolü). */
    for (int i = 0; i < 10; i++) {
        record_item(0, A, true);
    }
    /* C1 (1): 4 tüketim, 2 bekleme (10 ms + 30 ms = 40 ms -> ort 20 ms). */
    for (int i = 0; i < 4; i++) {
        record_item(1, A, false);
    }
    record_wait(1, 10000000ULL);
    record_wait(1, 30000000ULL);

    /* C2 (2): 6 tüketim, 3 bekleme (3 x 20 ms = 60 ms -> ort 20 ms). */
    for (int i = 0; i < 6; i++) {
        record_item(2, B, false);
    }
    record_wait(2, 20000000ULL);
    record_wait(2, 20000000ULL);
    record_wait(2, 20000000ULL);

    /* 3 deadlock, 2 saniye çalışma -> 90.0 deadlock/dk. */
    record_cycle();
    record_cycle();
    record_cycle();

    assert(metrics_save(csv_path, 2000000000ULL));

    FILE *fp = fopen(csv_path, "r");
    assert(fp != NULL);
    char line[512];
    assert(fgets(line, sizeof(line), fp) != NULL);
    assert(strcmp(line,
                  "id,elapsed_s,produced,consumed,throughput_per_s,"
                  "wait_count,mean_wait_ms,blocked_ms,deadlocks,deadlocks_per_min\n") == 0);

    /* P1 satırı */
    assert(fgets(line, sizeof(line), fp) != NULL);
    char id[32];
    double elapsed_s, tp, mean_w, blk, dl_per_min;
    unsigned long long prod, cons, waits, dlocks;
    assert(sscanf(line, "%31[^,],%lf,%llu,%llu,%lf,%llu,%lf,%lf,%llu,%lf",
                  id, &elapsed_s, &prod, &cons, &tp,
                  &waits, &mean_w, &blk, &dlocks, &dl_per_min) == 10);
    assert(strcmp(id, "P1") == 0);
    assert(prod == 10 && cons == 0 && waits == 0);
    assert(fabs(mean_w - 0.0) < 1e-6 && fabs(blk - 0.0) < 1e-6);
    assert(dlocks == 0);

    /* C1 satırı */
    assert(fgets(line, sizeof(line), fp) != NULL);
    assert(sscanf(line, "%31[^,],%lf,%llu,%llu,%lf,%llu,%lf,%lf,%llu,%lf",
                  id, &elapsed_s, &prod, &cons, &tp,
                  &waits, &mean_w, &blk, &dlocks, &dl_per_min) == 10);
    assert(strcmp(id, "C1") == 0);
    assert(prod == 0 && cons == 4 && waits == 2);
    assert(fabs(tp - 2.0) < 1e-6);
    assert(fabs(mean_w - 20.0) < 1e-6 && fabs(blk - 40.0) < 1e-6);

    /* C2 satırı */
    assert(fgets(line, sizeof(line), fp) != NULL);
    assert(sscanf(line, "%31[^,],%lf,%llu,%llu,%lf,%llu,%lf,%lf,%llu,%lf",
                  id, &elapsed_s, &prod, &cons, &tp,
                  &waits, &mean_w, &blk, &dlocks, &dl_per_min) == 10);
    assert(strcmp(id, "C2") == 0);
    assert(prod == 0 && cons == 6 && waits == 3);
    assert(fabs(tp - 3.0) < 1e-6);
    assert(fabs(mean_w - 20.0) < 1e-6 && fabs(blk - 60.0) < 1e-6);

    /* TOTAL satırı */
    assert(fgets(line, sizeof(line), fp) != NULL);
    assert(sscanf(line, "%31[^,],%lf,%llu,%llu,%lf,%llu,%lf,%lf,%llu,%lf",
                  id, &elapsed_s, &prod, &cons, &tp,
                  &waits, &mean_w, &blk, &dlocks, &dl_per_min) == 10);
    assert(strcmp(id, "TOTAL") == 0);
    assert(prod == 10 && cons == 10 && waits == 5);
    assert(fabs(elapsed_s - 2.0) < 1e-6);
    assert(fabs(tp - 5.0) < 1e-6);
    assert(fabs(blk - 100.0) < 1e-6);
    assert(fabs(mean_w - 20.0) < 1e-6);
    assert(dlocks == 3);
    assert(fabs(dl_per_min - 90.0) < 1e-6);
    fclose(fp);

    /* Sıfır süre (elapsed_ns = 0) durumunda nan/inf olmamalı. */
    assert(metrics_save(zero_csv_path, 0ULL));
    fp = fopen(zero_csv_path, "r");
    assert(fp != NULL);
    while (fgets(line, sizeof(line), fp)) {
        assert(strstr(line, "nan") == NULL);
        assert(strstr(line, "inf") == NULL);
    }
    fclose(fp);

    metrics_destroy();
    puts("[OK] test_metrics_known_values_and_zero_denom");
}

static void *log_spam_worker(void *arg) {
    size_t idx = *(size_t *)arg;
    for (int i = 0; i < 50; i++) {
        char msg[64];
        snprintf(msg, sizeof(msg), "eşzamanlı kayıt #%d", i);
        log_event(idx, msg);
    }
    return NULL;
}

static void test_concurrent_logger_and_errors(const char *log_path) {
    /* Geçersiz yol ile logger_init başarısız olmalı. */
    assert(!logger_init(""));
    assert(!logger_init(NULL));

    assert(logger_init(log_path));
    pthread_t threads[4];
    size_t indices[4] = {0, 1, 2, 3};
    for (int i = 0; i < 4; i++) {
        assert(pthread_create(&threads[i], NULL, log_spam_worker, &indices[i]) == 0);
    }
    for (int i = 0; i < 4; i++) {
        assert(pthread_join(threads[i], NULL) == 0);
    }
    logger_destroy();

    assert(count_lines(log_path) == 200);
    assert(file_contains(log_path, "[W0]"));
    assert(file_contains(log_path, "[W3]"));
    puts("[OK] test_concurrent_logger_and_errors");
}

int main(void) {
    const char *dir = getenv("TEST_OUT_DIR");
    if (dir == NULL || dir[0] == '\0') {
        dir = ".";
    }

    char p_log1[256], p_csv1[256];
    char p_log2[256], p_csv2[256];
    char p_log3[256], p_csv3[256];
    char p_log4[256], p_csv4[256];
    char p_csv5[256], p_csv5z[256];
    char p_log6[256];

    snprintf(p_log1, sizeof(p_log1), "%s/t1.log", dir);
    snprintf(p_csv1, sizeof(p_csv1), "%s/t1.csv", dir);
    snprintf(p_log2, sizeof(p_log2), "%s/t2.log", dir);
    snprintf(p_csv2, sizeof(p_csv2), "%s/t2.csv", dir);
    snprintf(p_log3, sizeof(p_log3), "%s/t3.log", dir);
    snprintf(p_csv3, sizeof(p_csv3), "%s/t3.csv", dir);
    snprintf(p_log4, sizeof(p_log4), "%s/t4.log", dir);
    snprintf(p_csv4, sizeof(p_csv4), "%s/t4.csv", dir);
    snprintf(p_csv5, sizeof(p_csv5), "%s/t5.csv", dir);
    snprintf(p_csv5z, sizeof(p_csv5z), "%s/t5_zero.csv", dir);
    snprintf(p_log6, sizeof(p_log6), "%s/t6.log", dir);

    test_acyclic_contention(p_log1, p_csv1);
    test_condition_waits(p_log2, p_csv2);
    test_cycle_dedup_and_recurrence(p_log3, p_csv3);
    test_timeout_cancel_no_deadlock(p_log4, p_csv4);
    test_metrics_known_values_and_zero_denom(p_csv5, p_csv5z);
    test_concurrent_logger_and_errors(p_log6);

    assert(!atomic_load(&test_failed));
    puts("Kişi 2 (deadlock/metrics/logger) tüm testleri geçti.");
    return 0;
}
