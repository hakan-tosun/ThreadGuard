#include "metrics.h"

#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

/* Ölçüm modülünün iç durumu.
 * Kilit sırası gereği metrics kilidi altından başka hiçbir modül kilidi alınmaz. */
static pthread_mutex_t metrics_lock;
static bool metrics_ready = false;
static size_t worker_count = 0;
static char worker_ids[LIMIT][16];
static uint64_t produced_items[LIMIT];
static uint64_t consumed_items[LIMIT];
static uint64_t wait_counts[LIMIT];
static uint64_t blocked_time_ns[LIMIT];
static uint64_t deadlock_count = 0;

bool metrics_init(const Config *cfg) {
    if (cfg == NULL || cfg->count == 0 || cfg->count > LIMIT) {
        fprintf(stderr, "metrics_init: geçersiz yapılandırma.\n");
        return false;
    }

    int rc = pthread_mutex_init(&metrics_lock, NULL);
    if (rc != 0) {
        fprintf(stderr, "metrics_init: mutex oluşturulamadı: %s\n", strerror(rc));
        return false;
    }

    worker_count = cfg->count;
    deadlock_count = 0;
    for (size_t i = 0; i < LIMIT; i++) {
        worker_ids[i][0] = '\0';
        produced_items[i] = 0;
        consumed_items[i] = 0;
        wait_counts[i] = 0;
        blocked_time_ns[i] = 0;
    }

    for (size_t i = 0; i < worker_count; i++) {
        snprintf(worker_ids[i], sizeof(worker_ids[i]), "%s", cfg->workers[i].id);
    }

    metrics_ready = true;
    return true;
}

void metrics_destroy(void) {
    if (!metrics_ready) {
        return;
    }
    metrics_ready = false;
    worker_count = 0;
    deadlock_count = 0;
    pthread_mutex_destroy(&metrics_lock);
}

void record_item(size_t who, int buf, bool produced) {
    if (!metrics_ready || (buf != A && buf != B)) {
        return;
    }

    pthread_mutex_lock(&metrics_lock);
    if (who < worker_count) {
        if (produced) {
            produced_items[who]++;
        } else {
            consumed_items[who]++;
        }
    }
    pthread_mutex_unlock(&metrics_lock);
}

void record_wait(size_t who, uint64_t ns) {
    if (!metrics_ready) {
        return;
    }

    pthread_mutex_lock(&metrics_lock);
    if (who < worker_count) {
        wait_counts[who]++;
        blocked_time_ns[who] += ns;
    }
    pthread_mutex_unlock(&metrics_lock);
}

void record_cycle(void) {
    if (!metrics_ready) {
        return;
    }

    pthread_mutex_lock(&metrics_lock);
    deadlock_count++;
    pthread_mutex_unlock(&metrics_lock);
}

bool metrics_save(const char *path, uint64_t elapsed_ns) {
    if (!metrics_ready || path == NULL || path[0] == '\0') {
        fprintf(stderr, "metrics_save: geçersiz durum veya dosya yolu.\n");
        return false;
    }

    /* Tutarlı bir anlık kopya al; dosya I/O'sunu kilit dışında yap. */
    size_t count = 0;
    char ids[LIMIT][16];
    uint64_t prod[LIMIT];
    uint64_t cons[LIMIT];
    uint64_t waits[LIMIT];
    uint64_t blocked[LIMIT];
    uint64_t cycles = 0;

    pthread_mutex_lock(&metrics_lock);
    count = worker_count;
    cycles = deadlock_count;
    for (size_t i = 0; i < count; i++) {
        memcpy(ids[i], worker_ids[i], sizeof(ids[i]));
        prod[i] = produced_items[i];
        cons[i] = consumed_items[i];
        waits[i] = wait_counts[i];
        blocked[i] = blocked_time_ns[i];
    }
    pthread_mutex_unlock(&metrics_lock);

    FILE *fp = fopen(path, "w");
    if (fp == NULL) {
        fprintf(stderr, "metrics_save: '%s' dosyası açılamadı: %s\n", path, strerror(errno));
        return false;
    }

    /* ARCHITECTURE.md sözleşmesindeki tam sütun başlığı. */
    if (fprintf(fp,
                "id,elapsed_s,produced,consumed,throughput_per_s,"
                "wait_count,mean_wait_ms,blocked_ms,deadlocks,deadlocks_per_min\n") < 0) {
        fprintf(stderr, "metrics_save: CSV başlığı yazılamadı: %s\n", strerror(errno));
        fclose(fp);
        return false;
    }

    const double elapsed_s = (double)elapsed_ns / 1000000000.0;
    uint64_t total_prod = 0;
    uint64_t total_cons = 0;
    uint64_t total_waits = 0;
    uint64_t total_blocked_ns = 0;

    for (size_t i = 0; i < count; i++) {
        total_prod += prod[i];
        total_cons += cons[i];
        total_waits += waits[i];
        total_blocked_ns += blocked[i];

        const double throughput = (elapsed_s > 0.0) ? ((double)cons[i] / elapsed_s) : 0.0;
        const double blocked_ms = (double)blocked[i] / 1000000.0;
        const double mean_wait_ms = (waits[i] > 0) ? (blocked_ms / (double)waits[i]) : 0.0;

        if (fprintf(fp,
                    "%s,%.6f,%" PRIu64 ",%" PRIu64 ",%.6f,%" PRIu64 ",%.6f,%.6f,0,0.000000\n",
                    ids[i], elapsed_s, prod[i], cons[i], throughput,
                    waits[i], mean_wait_ms, blocked_ms) < 0) {
            fprintf(stderr, "metrics_save: çalışan satırı yazılamadı: %s\n", strerror(errno));
            fclose(fp);
            return false;
        }
    }

    const double total_throughput = (elapsed_s > 0.0) ? ((double)total_cons / elapsed_s) : 0.0;
    const double total_blocked_ms = (double)total_blocked_ns / 1000000.0;
    const double total_mean_wait_ms =
        (total_waits > 0) ? (total_blocked_ms / (double)total_waits) : 0.0;
    const double deadlocks_per_min =
        (elapsed_s > 0.0) ? ((double)cycles * 60.0 / elapsed_s) : 0.0;

    if (fprintf(fp,
                "TOTAL,%.6f,%" PRIu64 ",%" PRIu64 ",%.6f,%" PRIu64 ",%.6f,%.6f,%" PRIu64 ",%.6f\n",
                elapsed_s, total_prod, total_cons, total_throughput,
                total_waits, total_mean_wait_ms, total_blocked_ms,
                cycles, deadlocks_per_min) < 0) {
        fprintf(stderr, "metrics_save: TOTAL satırı yazılamadı: %s\n", strerror(errno));
        fclose(fp);
        return false;
    }

    if (fflush(fp) != 0) {
        fprintf(stderr, "metrics_save: CSV dosyası boşaltılamadı: %s\n", strerror(errno));
        fclose(fp);
        return false;
    }

    if (fclose(fp) != 0) {
        fprintf(stderr, "metrics_save: CSV dosyası kapatılamadı: %s\n", strerror(errno));
        return false;
    }

    /* Terminal özeti. */
    printf("\n=== Performans Özeti ===\n");
    printf("Süre (sn)          : %.3f\n", elapsed_s);
    printf("Toplam üretim      : %" PRIu64 "\n", total_prod);
    printf("Toplam tüketim     : %" PRIu64 "\n", total_cons);
    printf("Verim (öğe/sn)     : %.3f\n", total_throughput);
    printf("Toplam bekleme     : %" PRIu64 "\n", total_waits);
    printf("Toplam bloke (ms)  : %.3f\n", total_blocked_ms);
    printf("Ort. bekleme (ms)  : %.3f\n", total_mean_wait_ms);
    printf("Deadlock sayısı    : %" PRIu64 "\n", cycles);
    printf("Deadlock / dk      : %.3f\n", deadlocks_per_min);
    printf("========================\n");
    fflush(stdout);

    return true;
}
