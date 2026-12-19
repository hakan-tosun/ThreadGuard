/* Yalnızca yaşam döngüsü testi. Gerçek deneylere bağlanmaz. */
#include "common.h"
#include "buffer.h"
#include "consumer.h"
#include "producer.h"
#include "deadlock.h"
#include "metrics.h"
#include "logger.h"
#include <stdatomic.h>
#include <assert.h>
#include <stdio.h>
static atomic_size_t entered;
static size_t expected;
static bool woke;

bool logger_init(const char *path) { return path!=NULL; }
bool metrics_init(const Config *cfg) { expected=cfg->count+1; return true; }
bool detector_init(const Config *cfg) { return cfg!=NULL; }
bool buffers_init(const Config *cfg) { return cfg!=NULL; }
void buffers_wake(void) { woke=true; }
void logger_destroy(void) {}
void metrics_destroy(void) {}
void detector_destroy(void) {}
void buffers_destroy(void) {}

static void *wait_stop(void) {
    ++entered;
    while (pause_ms(60000)) {}
    return NULL;
}
void *producer(void *p) {
    Task *t=p;
    assert(t->cfg->workers[t->index].id[0]=='P');
    return wait_stop();
}
void *consumer(void *p) {
    Task *t=p;
    assert(t->cfg->workers[t->index].id[0]=='C');
    return wait_stop();
}
void *monitor(void *p) { assert(p); return wait_stop(); }
bool metrics_save(const char *path,uint64_t elapsed) {
    (void)path;
    assert(woke && entered==expected && elapsed>=1000000000ULL);
    puts("Yaşam döngüsü testi geçti. Deney verisi üretilmedi.");
    return true;
}
