#include "buffer.h"
#include "consumer.h"
#include "deadlock.h"
#include "producer.h"
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static atomic_bool stop_flag;
static atomic_uint produced, consumed, waits, cycles;
static atomic_uint condition_waits;
static atomic_uint demo_messages;

bool stopping(void) { return atomic_load(&stop_flag); }
void request_stop(void) { atomic_store(&stop_flag, true); }
void worker_error(void) { request_stop(); }
bool pause_ms(unsigned ms) {
    struct timespec t = { (time_t)(ms / 1000), (long)(ms % 1000) * 1000000L };
    while (nanosleep(&t, &t) && !stopping()) {}
    return !stopping();
}
uint64_t now_ns(void) {
    struct timespec t;
    (void)clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ULL + (uint64_t)t.tv_nsec;
}
void track(size_t who, int buf, LockEvent event) {
    (void)who; (void)buf;
    if (event == EMPTY_WAIT || event == FULL_WAIT) atomic_fetch_add(&condition_waits, 1);
}
void record_item(size_t who, int buf, bool is_produced) {
    (void)who; (void)buf;
    if (is_produced) atomic_fetch_add(&produced, 1);
    else atomic_fetch_add(&consumed, 1);
}
void record_wait(size_t who, uint64_t ns) { (void)who; (void)ns; atomic_fetch_add(&waits, 1); }
void record_cycle(void) { atomic_fetch_add(&cycles, 1); }
void log_event(size_t who, const char *message) {
    (void)who;
    if (strstr(message, "demo:")) atomic_fetch_add(&demo_messages, 1);
}

static Config config(unsigned a, unsigned b, size_t count) {
    Config c = {0}; c.capacity[A] = a; c.capacity[B] = b; c.count = count;
    return c;
}

typedef struct { size_t who; int buffer; int value; bool result; } PutArg;
static void *blocked_put(void *p) {
    PutArg *a = p; a->result = put_item(a->who, a->buffer, a->value); return NULL;
}
static void *blocked_take(void *p) {
    PutArg *a = p; int value; a->result = take_item(a->who, a->buffer, &value); return NULL;
}

typedef struct { size_t who; int start, n; long long sum; } ManyArg;
static void *many_put(void *p) {
    ManyArg *a = p;
    for (int i=0; i<a->n; ++i) assert(put_item(a->who, A, a->start+i));
    return NULL;
}

static void *run_task(void *p) {
    Task *t = p;
    return t->cfg->workers[t->index].input == NONE ? producer(t) : consumer(t);
}
static void *many_take(void *p) {
    ManyArg *a = p;
    for (int i=0; i<a->n; ++i) {
        int value; assert(take_item(a->who, A, &value)); a->sum += value;
    }
    return NULL;
}

static void stop_waiter(PutArg *arg, bool producer_waits) {
    unsigned before = atomic_load(&condition_waits);
    pthread_t thread;
    if (producer_waits) {
        assert(put_item(0, A, 7));
        assert(pthread_create(&thread, NULL, blocked_put, arg) == 0);
    } else assert(pthread_create(&thread, NULL, blocked_take, arg) == 0);
    for (unsigned elapsed=0; elapsed<1000 && atomic_load(&condition_waits)==before; elapsed+=2)
        (void)pause_ms(2);
    assert(atomic_load(&condition_waits) > before);
    request_stop();
    buffers_wake();
    assert(pthread_join(thread, NULL) == 0);
    assert(!arg->result);
    buffers_destroy();
    atomic_store(&stop_flag, false);
}

int main(void) {
    Config c = config(1, 1, 4);
    assert(buffers_init(&c));
    assert(put_item(0, A, 41));
    PutArg capacity = {0, A, 42, false}; pthread_t capacity_thread;
    assert(pthread_create(&capacity_thread, NULL, blocked_put, &capacity) == 0);
    (void)pause_ms(20);
    int value;
    assert(take_item(1, A, &value) && value == 41);
    assert(pthread_join(capacity_thread, NULL) == 0 && capacity.result);
    assert(take_item(1, A, &value) && value == 42);
    assert(put_item(0, A, 9)); assert(take_item(1, A, &value) && value == 9);
    buffers_destroy();

    c = config(1, 0, 1);
    assert(buffers_init(&c));
    PutArg empty = {0, A, 0, true}; stop_waiter(&empty, false);
    assert(buffers_init(&c));
    PutArg full = {0, A, 8, true}; stop_waiter(&full, true);

    c = config(7, 0, 8);
    assert(buffers_init(&c));
    pthread_t threads[8]; ManyArg args[8];
    for (int i=0; i<4; ++i) {
        args[i] = (ManyArg){(size_t)i, i*2000, 2000, 0};
        assert(pthread_create(&threads[i], NULL, many_put, &args[i]) == 0);
    }
    for (int i=0; i<4; ++i) {
        args[i+4] = (ManyArg){(size_t)(i+4), 0, 2000, 0};
        assert(pthread_create(&threads[i+4], NULL, many_take, &args[i+4]) == 0);
    }
    long long sum=0;
    for (int i=0; i<8; ++i) assert(pthread_join(threads[i], NULL) == 0);
    for (int i=4; i<8; ++i) sum += args[i].sum;
    assert(sum == (long long)7999*8000/2);
    assert(atomic_load(&produced) == 8004 && atomic_load(&consumed) == 8003);
    assert(atomic_load(&waits) > 0);
    buffers_destroy();

    c = config(8, 8, 5);
    strcpy(c.workers[0].id, "P1"); c.workers[0].input=NONE; c.workers[0].output=A; c.workers[0].ms=1;
    strcpy(c.workers[1].id, "C1"); c.workers[1].input=A; c.workers[1].output=B; c.workers[1].ms=1;
    strcpy(c.workers[2].id, "C2"); c.workers[2].input=B; c.workers[2].output=A; c.workers[2].ms=1;
    strcpy(c.workers[3].id, "C3"); c.workers[3].input=A; c.workers[3].output=NONE; c.workers[3].ms=1;
    strcpy(c.workers[4].id, "C4"); c.workers[4].input=B; c.workers[4].output=NONE; c.workers[4].ms=1;
    assert(buffers_init(&c));
    Task tasks[5];
    for (size_t i=0; i<5; ++i) {
        tasks[i] = (Task){&c, i, true};
        assert(pthread_create(&threads[i], NULL, run_task, &tasks[i]) == 0);
    }
    (void)pause_ms(1200);
    request_stop(); buffers_wake();
    for (int i=0; i<5; ++i) assert(pthread_join(threads[i], NULL) == 0);
    assert(atomic_load(&demo_messages) >= 2);
    assert(atomic_load(&produced) > 8004 && atomic_load(&consumed) > 8003);
    buffers_destroy();
    puts("thread-system: FIFO, kapasite, kapanış ve çoklu erişim başarılı");
    return 0;
}
