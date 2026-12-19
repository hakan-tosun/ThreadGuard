#include "buffer.h"
#include "deadlock.h"
#include "logger.h"
#include "metrics.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    int *items;
    size_t head, tail, count, capacity;
    pthread_mutex_t mutex;
    pthread_cond_t not_empty, not_full;
    bool mutex_ok, empty_ok, full_ok;
} Buffer;

static Buffer buffers[2];
static pthread_mutex_t demo_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t demo_cond = PTHREAD_COND_INITIALIZER;
static unsigned demo_ready;
static bool initialized;
static const Config *active_config;

static const char *buffer_name(int b) { return b == A ? "A" : "B"; }

static void report_pthread(size_t who, const char *what, int rc) {
    char msg[160];
    (void)snprintf(msg, sizeof msg, "%s hatası: %s", what, strerror(rc));
    log_event(who, msg);
    worker_error();
}

/* Önce isteği izleyiciye bildiririz. İlk deneme meşgul dönerse beklemeyi ölçeriz. */
static bool lock_buffer(size_t who, int b) {
    Buffer *q = &buffers[b];
    uint64_t start = now_ns();
    track(who, b, WANT);
    int rc = pthread_mutex_trylock(&q->mutex);
    if (rc == EBUSY) {
        char msg[128];
        (void)snprintf(msg, sizeof msg, "%s kilidi çekişmesi", buffer_name(b));
        log_event(who, msg);
        rc = pthread_mutex_lock(&q->mutex);
        uint64_t end = now_ns();
        if (end >= start) record_wait(who, end - start);
    }
    if (rc != 0) {
        track(who, b, CANCEL);
        report_pthread(who, "mutex kilitleme", rc);
        return false;
    }
    track(who, b, HELD);
    char msg[128];
    (void)snprintf(msg, sizeof msg, "%s kilidi alındı", buffer_name(b));
    log_event(who, msg);
    return true;
}

static bool unlock_buffer(size_t who, int b) {
    char msg[128];
    (void)snprintf(msg, sizeof msg, "%s kilidi bırakılıyor", buffer_name(b));
    log_event(who, msg);
    track(who, b, RELEASE);
    int rc = pthread_mutex_unlock(&buffers[b].mutex);
    if (rc != 0) { report_pthread(who, "mutex bırakma", rc); return false; }
    return true;
}

bool buffers_init(const Config *cfg) {
    if (!cfg || initialized) return false;
    for (int b = A; b <= B; ++b) {
        Buffer *q = &buffers[b];
        int rc;
        *q = (Buffer){0};
        q->capacity = cfg->capacity[b];
        if (!q->capacity) continue;
        if (q->capacity > SIZE_MAX / sizeof *q->items) goto fail;
        q->items = calloc(q->capacity, sizeof *q->items);
        if (!q->items) goto fail;
        rc = pthread_mutex_init(&q->mutex, NULL);
        if (rc) goto fail;
        q->mutex_ok = true;
        rc = pthread_cond_init(&q->not_empty, NULL);
        if (rc) goto fail;
        q->empty_ok = true;
        rc = pthread_cond_init(&q->not_full, NULL);
        if (rc) goto fail;
        q->full_ok = true;
    }
    demo_ready = 0;
    active_config = cfg;
    initialized = true;
    return true;
fail:
    buffers_destroy();
    return false;
}

/* Kapanışta hem boş hem dolu tamponlarda uyuyan çalışanlar durdurma bayrağını tekrar okumalıdır. */
void buffers_wake(void) {
    for (int b = A; b <= B; ++b) {
        Buffer *q = &buffers[b];
        if (!q->mutex_ok) continue;
        if (pthread_mutex_lock(&q->mutex) != 0) { worker_error(); continue; }
        if (q->empty_ok) (void)pthread_cond_broadcast(&q->not_empty);
        if (q->full_ok) (void)pthread_cond_broadcast(&q->not_full);
        (void)pthread_mutex_unlock(&q->mutex);
    }
    (void)pthread_mutex_lock(&demo_mutex);
    (void)pthread_cond_broadcast(&demo_cond);
    (void)pthread_mutex_unlock(&demo_mutex);
}

void buffers_destroy(void) {
    for (int b = A; b <= B; ++b) {
        Buffer *q = &buffers[b];
        if (q->full_ok) (void)pthread_cond_destroy(&q->not_full);
        if (q->empty_ok) (void)pthread_cond_destroy(&q->not_empty);
        if (q->mutex_ok) (void)pthread_mutex_destroy(&q->mutex);
        free(q->items);
        *q = (Buffer){0};
    }
    initialized = false;
    active_config = NULL;
}

/* Koşul beklemesi mutex kilidini geçici bırakır. İzleyicide sahiplik de aynı sırayla güncellenir. */
static bool wait_condition(size_t who, int b, Buffer *q, bool empty) {
    uint64_t start = now_ns();
    track(who, b, empty ? EMPTY_WAIT : FULL_WAIT);
    int rc = pthread_cond_wait(empty ? &q->not_empty : &q->not_full, &q->mutex);
    uint64_t end = now_ns();
    if (end >= start) record_wait(who, end - start);
    if (rc != 0) {
        report_pthread(who, "koşul bekleme", rc);
        return false;
    }
    track(who, b, RESUME);
    char msg[128];
    (void)snprintf(msg, sizeof msg, "%s koşul beklemesinden uyandı", buffer_name(b));
    log_event(who, msg);
    return true;
}

/* Uyanınca başka üretici kalan yeri almış olabilir. Kapasiteyi kilit altında yeniden sınarız. */
bool put_item(size_t who, int b, int value) {
    if (!initialized || (b != A && b != B) || !buffers[b].capacity) return false;
    Buffer *q = &buffers[b];
    if (!lock_buffer(who, b)) return false;
    while (q->count == q->capacity && !stopping()) {
        if (!wait_condition(who, b, q, false)) { (void)unlock_buffer(who,b); return false; }
    }
    if (stopping()) { (void)unlock_buffer(who,b); return false; }
    q->items[q->tail] = value;
    q->tail = (q->tail + 1) % q->capacity;
    ++q->count;
    record_item(who, b, true);
    char msg[160];
    (void)snprintf(msg, sizeof msg, "%s tamponuna %d üretildi (doluluk %zu/%zu)", buffer_name(b), value, q->count, q->capacity);
    log_event(who, msg);
    (void)pthread_cond_signal(&q->not_empty);
    return unlock_buffer(who, b);
}

/* FIFO başını ilerletip boşalan yer için bir üreticiyi uyandırırız. */
bool take_item(size_t who, int b, int *value) {
    if (!initialized || (b != A && b != B) || !value || !buffers[b].capacity) return false;
    Buffer *q = &buffers[b];
    if (!lock_buffer(who, b)) return false;
    while (q->count == 0 && !stopping()) {
        if (!wait_condition(who, b, q, true)) { (void)unlock_buffer(who,b); return false; }
    }
    if (stopping()) { (void)unlock_buffer(who,b); return false; }
    *value = q->items[q->head];
    q->head = (q->head + 1) % q->capacity;
    --q->count;
    record_item(who, b, false);
    char msg[160];
    (void)snprintf(msg, sizeof msg, "%s tamponundan %d tüketildi (doluluk %zu/%zu)", buffer_name(b), *value, q->count, q->capacity);
    log_event(who, msg);
    (void)pthread_cond_signal(&q->not_full);
    return unlock_buffer(who, b);
}

static bool demo_acquire(size_t who, int b, bool timed) {
    uint64_t start = now_ns();
    track(who, b, WANT);
    int rc = pthread_mutex_trylock(&buffers[b].mutex);
    if (rc == EBUSY) {
        log_event(who, "demo: kilit çekişmesi");
        if (!timed) rc = pthread_mutex_lock(&buffers[b].mutex);
        else {
            struct timespec deadline;
            (void)clock_gettime(CLOCK_REALTIME, &deadline);
            deadline.tv_nsec += 500000000L;
            if (deadline.tv_nsec >= 1000000000L) { ++deadline.tv_sec; deadline.tv_nsec -= 1000000000L; }
            rc = pthread_mutex_timedlock(&buffers[b].mutex, &deadline);
        }
        uint64_t end = now_ns();
        if (end >= start) record_wait(who, end - start);
    }
    if (!rc) {
        track(who, b, HELD);
        char msg[128];
        (void)snprintf(msg, sizeof msg, "demo: %s kilidi alındı", buffer_name(b));
        log_event(who, msg);
        return true;
    }
    track(who, b, CANCEL);
    if (rc == ETIMEDOUT) log_event(who, "demo: 500 ms kilit zaman aşımı; deadlock detector sonucu belirleyecek");
    else report_pthread(who, "demo kilidi", rc);
    return false;
}

/* İki taraf ilk kilidi almadan ikinci istek başlamaz. Süre sınırları kapanışta sonsuz beklemeyi önler. */
void demo_locks(size_t who, int first) {
    if (!initialized || (first != A && first != B) || stopping()) return;
    if (!active_config || who >= active_config->count) return;
    const Worker *w = &active_config->workers[who];
    bool c1 = !strcmp(w->id, "C1") && first == A && w->input == A && w->output == B;
    bool c2 = !strcmp(w->id, "C2") && first == B && w->input == B && w->output == A;
    if (!c1 && !c2) return;
    /* main demo işaretini Task içinde taşır; çağıran kimliği C1/C2 olarak doğrulanır. */
    (void)pthread_mutex_lock(&demo_mutex);
    if (demo_ready >= 2) { (void)pthread_mutex_unlock(&demo_mutex); return; }
    (void)pthread_mutex_unlock(&demo_mutex);
    if (!demo_acquire(who, first, false)) return;
    (void)pthread_mutex_lock(&demo_mutex);
    ++demo_ready;
    (void)pthread_cond_broadcast(&demo_cond);
    struct timespec until;
    (void)clock_gettime(CLOCK_REALTIME, &until);
    until.tv_nsec += 500000000L;
    if (until.tv_nsec >= 1000000000L) { ++until.tv_sec; until.tv_nsec -= 1000000000L; }
    while (demo_ready < 2 && !stopping()) {
        int rc = pthread_cond_timedwait(&demo_cond, &demo_mutex, &until);
        if (rc == ETIMEDOUT || rc != 0) break;
    }
    bool both = demo_ready >= 2 && !stopping();
    (void)pthread_mutex_unlock(&demo_mutex);
    int second = first == A ? B : A;
    bool second_held = both && demo_acquire(who, second, true);
    if (second_held) (void)unlock_buffer(who, second);
    (void)unlock_buffer(who, first);
}
