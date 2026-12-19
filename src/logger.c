#include "logger.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

/* Eşzamanlı log yazımını koruyan iç durum.
 * Kilit sırası gereği logger kilidi altından başka hiçbir modül kilidi alınmaz. */
static pthread_mutex_t log_lock;
static FILE *log_file = NULL;
static bool log_ready = false;
static bool write_error_reported = false;

/* Güvenli şekilde sistem saatinden okunabilir zaman damgası üretir. */
static void format_timestamp(char *buf, size_t size) {
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        snprintf(buf, size, "0000-00-00 00:00:00.000");
        return;
    }

    struct tm tm_info;
#if defined(_WIN32)
    /* Windows/MinGW derlemesinde localtime_r bulunmayabilir. */
    if (localtime_s(&tm_info, &ts.tv_sec) != 0) {
        snprintf(buf, size, "0000-00-00 00:00:00.000");
        return;
    }
#else
    if (localtime_r(&ts.tv_sec, &tm_info) == NULL) {
        snprintf(buf, size, "0000-00-00 00:00:00.000");
        return;
    }
#endif

    char date_part[32];
    if (strftime(date_part, sizeof(date_part), "%Y-%m-%d %H:%M:%S", &tm_info) == 0) {
        snprintf(buf, size, "0000-00-00 00:00:00.000");
        return;
    }
    long ms = ts.tv_nsec / 1000000L;
    snprintf(buf, size, "%s.%03ld", date_part, ms);
}

bool logger_init(const char *path) {
    if (path == NULL || path[0] == '\0') {
        fprintf(stderr, "logger_init: geçersiz log dosya yolu.\n");
        return false;
    }

    int rc = pthread_mutex_init(&log_lock, NULL);
    if (rc != 0) {
        fprintf(stderr, "logger_init: mutex oluşturulamadı: %s\n", strerror(rc));
        return false;
    }

    FILE *fp = fopen(path, "w");
    if (fp == NULL) {
        fprintf(stderr, "logger_init: '%s' dosyası açılamadı: %s\n", path, strerror(errno));
        pthread_mutex_destroy(&log_lock);
        return false;
    }

    log_file = fp;
    write_error_reported = false;
    log_ready = true;
    return true;
}

void logger_destroy(void) {
    if (!log_ready) {
        return;
    }

    pthread_mutex_lock(&log_lock);
    FILE *fp = log_file;
    log_file = NULL;
    log_ready = false;
    pthread_mutex_unlock(&log_lock);

    if (fp != NULL && fclose(fp) != 0) {
        fprintf(stderr, "logger_destroy: log dosyası kapatılırken hata: %s\n", strerror(errno));
    }

    pthread_mutex_destroy(&log_lock);
}

void log_event(size_t who, const char *message) {
    if (!log_ready || message == NULL) {
        return;
    }

    char timestamp[40];
    format_timestamp(timestamp, sizeof(timestamp));

    char who_label[32];
    if (who == SIZE_MAX) {
        snprintf(who_label, sizeof(who_label), "MONITOR");
    } else {
        snprintf(who_label, sizeof(who_label), "W%zu", who);
    }

    /* Tek bir satırı atomik olarak yazıp tamponu boşaltır. */
    pthread_mutex_lock(&log_lock);
    if (log_file != NULL) {
        int written = fprintf(log_file, "[%s] [%s] %s\n", timestamp, who_label, message);
        int flushed = fflush(log_file);
        if (written < 0 || flushed != 0 || ferror(log_file)) {
            if (!write_error_reported) {
                write_error_reported = true;
                fprintf(stderr, "log_event: log dosyasına yazma hatası: %s\n", strerror(errno));
            }
            worker_error();
        }
    }
    pthread_mutex_unlock(&log_lock);
}
