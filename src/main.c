#include "config.h"
#include "buffer.h"
#include "consumer.h"
#include "producer.h"
#include "metrics.h"
#include "logger.h"
#include "deadlock.h"
#include <stdio.h>
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>
#include <time.h>
#include <errno.h>

static atomic_bool stop, failed, ready;

bool stopping(void) { return atomic_load(&stop); }
void request_stop(void) { atomic_store(&stop,true); }
void worker_error(void) { atomic_store(&failed,true); request_stop(); }

uint64_t now_ns(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC,&t)) { worker_error(); return 0; }
    return (uint64_t)t.tv_sec*1000000000ULL+t.tv_nsec;
}

/* Uzun aralıklar kapanışı geciktirmesin. Mutlak hedef, sapmayı azaltır. */
bool pause_ms(unsigned ms) {
    uint64_t end = now_ns()+ms*1000000ULL;
    while (!stopping()) {
        uint64_t n = now_ns();
        if (n>=end) return !stopping();
        uint64_t left = end-n;
        struct timespec delay = {0, left>10000000 ? 10000000L : (long)left};
        if (nanosleep(&delay,NULL) && errno!=EINTR) worker_error();
    }
    return false;
}

/* Eksik thread grubunu çalıştırmamak için ortak başlangıç kapısı. */
static void *launch(void *arg) {
    Task *t = arg;
    while (!atomic_load(&ready))
        if (!pause_ms(1)) return NULL;
    if (stopping()) return NULL;
    if (t->index==t->cfg->count) return monitor((void *)t->cfg);
    return t->cfg->workers[t->index].input==NONE ? producer(t) : consumer(t);
}

static bool valid_demo(const Config *cfg) {
    bool one=false, two=false;
    for (size_t i=0;i<cfg->count;i++) {
        const Worker *w=&cfg->workers[i];
        if (!strcmp(w->id,"C1") && w->input==A && w->output==B) one=true;
        if (!strcmp(w->id,"C2") && w->input==B && w->output==A) two=true;
    }
    return one && two;
}

int main(int argc,char **argv) {
    bool demo = argc==5 && !strcmp(argv[4],"--demo");
    if ((argc!=4 && !demo) || !strcmp(argv[1],argv[2]) ||
        !strcmp(argv[1],argv[3]) || !strcmp(argv[2],argv[3])) {
        fprintf(stderr,"Kullanım: %s ayar.txt olay.log sonuç.csv [--demo]\n",argv[0]);
        return 2;
    }
    Config cfg;
    if (!load_config(argv[1],&cfg)) return 2;
    if (demo && !valid_demo(&cfg)) {
        fprintf(stderr,"Demo için A>C1>B ve B>C2>A gerekli\n");
        return 2;
    }
    int status=1;
    if (!logger_init(argv[2])) return 1;
    if (!metrics_init(&cfg)) goto log_end;
    if (!detector_init(&cfg)) goto metrics_end;
    if (!buffers_init(&cfg)) goto detector_end;

    pthread_t ids[LIMIT+1];
    Task tasks[LIMIT+1];
    size_t n=0;
    for (;n<=cfg.count;++n) {
        tasks[n]=(Task){&cfg,n,demo};
        int rc=pthread_create(&ids[n],NULL,launch,&tasks[n]);
        if (rc) {
            fprintf(stderr,"pthread_create: %s\n",strerror(rc));
            worker_error();
            break;
        }
    }
    uint64_t start=now_ns();
    atomic_store(&ready,true);
    bool full=pause_ms(cfg.seconds*1000U);
    request_stop();
    uint64_t end=now_ns();
    buffers_wake();
    for (size_t i=0;i<n;i++) {
        int rc=pthread_join(ids[i],NULL);
        if (rc) {
            fprintf(stderr,"pthread_join: %s\n",strerror(rc));
            return 1; /* Yaşayan thread'in belleğini serbest bırakma. */
        }
    }
    if (full && !atomic_load(&failed) && metrics_save(argv[3],end-start)) {
        printf("%s tamamlandı (%zu çalışan). Sonuç: %s\n",argv[1],cfg.count,argv[3]);
        status=0;
    } else fprintf(stderr,"Deney tamamlanamadı veya sonuç yazılamadı.\n");
    buffers_destroy();
detector_end:
    detector_destroy();
metrics_end:
    metrics_destroy();
log_end:
    logger_destroy();
    return status;
}
