#include "deadlock.h"
#include "logger.h"
#include "metrics.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

enum { BUF_COUNT = 2, MONITOR_INTERVAL_MS = 10 };

/* Döngü bulma ve kopyalama için kullanılan anlık grafik görüntüsü. */
typedef struct {
    size_t count;
    size_t owner[BUF_COUNT];
    int waiting_for[LIMIT];
    bool in_cond_wait[LIMIT];
    int cond_buf[LIMIT];
} GraphSnapshot;

/* Bulunan döngü: nodes[k] çalışanı bufs[k] kilidini bekliyor,
 * o kilidin sahibi nodes[(k + 1) % len] çalışanıdır. */
typedef struct {
    size_t len;
    size_t nodes[LIMIT];
    int bufs[LIMIT];
} Cycle;

/* İzleme modülünün iç durumu.
 * Kilit kuralı: detector_lock altından logger, metrics veya buffer kilidi ALINMAZ. */
static pthread_mutex_t detector_lock;
static bool detector_ready = false;
static size_t worker_count = 0;
static char worker_ids[LIMIT][16];

static size_t buf_owner[BUF_COUNT];
static int worker_waiting[LIMIT];
static bool worker_holds[LIMIT][BUF_COUNT];
static bool worker_cond_wait[LIMIT];
static int worker_cond_buf[LIMIT];
static bool worker_full_wait[LIMIT];

/* Halihazırda bildirilmiş ve devam eden tekil döngü imzası. */
static bool cycle_active = false;
static Cycle active_cycle;

static const char *buf_name(int buf) {
    if (buf == A) return "A";
    if (buf == B) return "B";
    return "?";
}

/* Döngüyü en küçük çalışan indisi başa gelecek şekilde kanonikleştirir.
 * Böylece aynı döngüye farklı düğümden girilse de aynı imza elde edilir. */
static void canonicalize_cycle(Cycle *c) {
    if (c->len <= 1) {
        return;
    }

    size_t min_pos = 0;
    for (size_t i = 1; i < c->len; i++) {
        if (c->nodes[i] < c->nodes[min_pos]) {
            min_pos = i;
        }
    }

    if (min_pos == 0) {
        return;
    }

    size_t tmp_nodes[LIMIT];
    int tmp_bufs[LIMIT];
    for (size_t i = 0; i < c->len; i++) {
        size_t src = (min_pos + i) % c->len;
        tmp_nodes[i] = c->nodes[src];
        tmp_bufs[i] = c->bufs[src];
    }
    memcpy(c->nodes, tmp_nodes, c->len * sizeof(c->nodes[0]));
    memcpy(c->bufs, tmp_bufs, c->len * sizeof(c->bufs[0]));
}

static bool cycles_equal(const Cycle *x, const Cycle *y) {
    if (x->len != y->len) {
        return false;
    }
    for (size_t i = 0; i < x->len; i++) {
        if (x->nodes[i] != y->nodes[i] || x->bufs[i] != y->bufs[i]) {
            return false;
        }
    }
    return true;
}

/* DFS ile bekleyen -> sahip kenarları üzerinde döngü arar.
 * color: 0 = ziyaret edilmedi, 1 = yığında (gri), 2 = tamamlandı (siyah). */
static bool dfs_visit(const GraphSnapshot *g, size_t u,
                      unsigned char color[LIMIT],
                      size_t stack_nodes[LIMIT],
                      int stack_bufs[LIMIT],
                      size_t depth,
                      Cycle *out) {
    color[u] = 1;
    stack_nodes[depth] = u;

    int b = g->waiting_for[u];
    if (b == A || b == B) {
        size_t v = g->owner[b];
        if (v < g->count) {
            stack_bufs[depth] = b;
            if (color[v] == 1) {
                /* Geri kenar bulundu: v'den mevcut derinliğe kadar döngüyü çıkar. */
                size_t start = 0;
                for (size_t i = 0; i <= depth; i++) {
                    if (stack_nodes[i] == v) {
                        start = i;
                        break;
                    }
                }
                out->len = depth - start + 1;
                for (size_t i = 0; i < out->len; i++) {
                    out->nodes[i] = stack_nodes[start + i];
                    out->bufs[i] = stack_bufs[start + i];
                }
                canonicalize_cycle(out);
                return true;
            }
            if (color[v] == 0) {
                if (dfs_visit(g, v, color, stack_nodes, stack_bufs, depth + 1, out)) {
                    return true;
                }
            }
        }
    }

    color[u] = 2;
    return false;
}

static bool find_cycle(const GraphSnapshot *g, Cycle *out) {
    unsigned char color[LIMIT];
    size_t stack_nodes[LIMIT];
    int stack_bufs[LIMIT];
    memset(color, 0, sizeof(color));

    for (size_t i = 0; i < g->count; i++) {
        if (color[i] == 0 && (g->waiting_for[i] == A || g->waiting_for[i] == B)) {
            if (dfs_visit(g, i, color, stack_nodes, stack_bufs, 0, out)) {
                return true;
            }
        }
    }
    return false;
}

/* detector_lock altındayken döngünün hâlâ geçerli olup olmadığını doğrular. */
static bool cycle_still_valid_locked(const Cycle *c) {
    if (c->len == 0) {
        return false;
    }
    for (size_t i = 0; i < c->len; i++) {
        size_t u = c->nodes[i];
        int b = c->bufs[i];
        size_t v = c->nodes[(i + 1) % c->len];
        if (u >= worker_count || v >= worker_count || (b != A && b != B)) {
            return false;
        }
        if (worker_waiting[u] != b || buf_owner[b] != v) {
            return false;
        }
    }
    return true;
}

/* Döngüyü okunabilir zincir biçiminde (thread ve tampon adlarıyla) oluşturur. */
static void format_cycle_message(const Cycle *c, char ids[LIMIT][16],
                                 char *buf, size_t size) {
    size_t used = 0;
    int n = snprintf(buf + used, size - used, "KİLİTLENME (DEADLOCK): ");
    if (n > 0 && (size_t)n < size - used) {
        used += (size_t)n;
    }
    for (size_t i = 0; i < c->len; i++) {
        size_t u = c->nodes[i];
        n = snprintf(buf + used, size - used, "%s -> [%s] -> ", ids[u], buf_name(c->bufs[i]));
        if (n < 0 || (size_t)n >= size - used) {
            return;
        }
        used += (size_t)n;
    }
    snprintf(buf + used, size - used, "%s", ids[c->nodes[0]]);
}

bool detector_init(const Config *cfg) {
    if (cfg == NULL || cfg->count == 0 || cfg->count > LIMIT) {
        fprintf(stderr, "detector_init: geçersiz yapılandırma.\n");
        return false;
    }

    int rc = pthread_mutex_init(&detector_lock, NULL);
    if (rc != 0) {
        fprintf(stderr, "detector_init: mutex oluşturulamadı: %s\n", strerror(rc));
        return false;
    }

    worker_count = cfg->count;
    for (int b = 0; b < BUF_COUNT; b++) {
        buf_owner[b] = SIZE_MAX;
    }
    for (size_t i = 0; i < LIMIT; i++) {
        worker_ids[i][0] = '\0';
        worker_waiting[i] = NONE;
        worker_holds[i][A] = false;
        worker_holds[i][B] = false;
        worker_cond_wait[i] = false;
        worker_cond_buf[i] = NONE;
        worker_full_wait[i] = false;
    }
    for (size_t i = 0; i < worker_count; i++) {
        snprintf(worker_ids[i], sizeof(worker_ids[i]), "%s", cfg->workers[i].id);
    }

    cycle_active = false;
    memset(&active_cycle, 0, sizeof(active_cycle));
    detector_ready = true;
    return true;
}

void detector_destroy(void) {
    if (!detector_ready) {
        return;
    }
    detector_ready = false;
    worker_count = 0;
    cycle_active = false;
    pthread_mutex_destroy(&detector_lock);
}

void track(size_t who, int buf, LockEvent event) {
    if (!detector_ready || (buf != A && buf != B)) {
        return;
    }

    /* Log mesajını kilit dışında yazmak için tampon. */
    char pending_log[160];
    pending_log[0] = '\0';

    pthread_mutex_lock(&detector_lock);
    if (who >= worker_count) {
        pthread_mutex_unlock(&detector_lock);
        return;
    }

    switch (event) {
    case WANT:
        worker_waiting[who] = buf;
        if (buf_owner[buf] != SIZE_MAX && buf_owner[buf] != who) {
            snprintf(pending_log, sizeof(pending_log),
                     "Kaynak çekişmesi: %s çalışanı %s kilidini bekliyor (sahibi: %s)",
                     worker_ids[who], buf_name(buf), worker_ids[buf_owner[buf]]);
        }
        break;

    case HELD:
        if (worker_waiting[who] == buf) {
            worker_waiting[who] = NONE;
        }
        buf_owner[buf] = who;
        worker_holds[who][buf] = true;
        worker_cond_wait[who] = false;
        worker_cond_buf[who] = NONE;
        worker_full_wait[who] = false;
        break;

    case RELEASE:
        if (buf_owner[buf] == who) {
            buf_owner[buf] = SIZE_MAX;
        }
        worker_holds[who][buf] = false;
        if (worker_waiting[who] == buf) {
            worker_waiting[who] = NONE;
        }
        break;

    case CANCEL:
        if (worker_waiting[who] == buf) {
            worker_waiting[who] = NONE;
        }
        break;

    case EMPTY_WAIT:
    case FULL_WAIT:
        /* Koşul beklemesi sırasında mutex atomik olarak bırakılır; sahibi grafikten düşür. */
        if (buf_owner[buf] == who) {
            buf_owner[buf] = SIZE_MAX;
        }
        worker_holds[who][buf] = false;
        worker_cond_wait[who] = true;
        worker_cond_buf[who] = buf;
        worker_full_wait[who] = (event == FULL_WAIT);
        break;

    case RESUME:
        /* pthread_cond_wait dönüşünde mutex yeniden alınmıştır; sahipliği geri yükle. */
        buf_owner[buf] = who;
        worker_holds[who][buf] = true;
        worker_cond_wait[who] = false;
        worker_cond_buf[who] = NONE;
        worker_full_wait[who] = false;
        if (worker_waiting[who] == buf) {
            worker_waiting[who] = NONE;
        }
        break;
    }

    pthread_mutex_unlock(&detector_lock);

    /* Kilit bırakıldıktan sonra loglama yapılır (kilit sırası güvenliği). */
    if (pending_log[0] != '\0') {
        log_event(who, pending_log);
    }
}

/* Tek bir izleme turu: kopya al, DFS çalıştır, döngüyü yeniden doğrula ve bildir. */
static void scan_once(void) {
    GraphSnapshot snap;
    char ids_copy[LIMIT][16];

    pthread_mutex_lock(&detector_lock);
    if (!detector_ready) {
        pthread_mutex_unlock(&detector_lock);
        return;
    }
    snap.count = worker_count;
    for (int b = 0; b < BUF_COUNT; b++) {
        snap.owner[b] = buf_owner[b];
    }
    for (size_t i = 0; i < snap.count; i++) {
        snap.waiting_for[i] = worker_waiting[i];
        snap.in_cond_wait[i] = worker_cond_wait[i];
        snap.cond_buf[i] = worker_cond_buf[i];
        memcpy(ids_copy[i], worker_ids[i], sizeof(ids_copy[i]));
    }
    pthread_mutex_unlock(&detector_lock);

    Cycle found;
    memset(&found, 0, sizeof(found));
    bool has_cycle = find_cycle(&snap, &found);

    if (!has_cycle) {
        pthread_mutex_lock(&detector_lock);
        cycle_active = false;
        memset(&active_cycle, 0, sizeof(active_cycle));
        pthread_mutex_unlock(&detector_lock);
        return;
    }

    /* Bildirmeden önce döngünün hâlâ geçerli olduğunu yeniden doğrula. */
    bool should_report = false;
    pthread_mutex_lock(&detector_lock);
    if (detector_ready && cycle_still_valid_locked(&found)) {
        if (!cycle_active || !cycles_equal(&found, &active_cycle)) {
            cycle_active = true;
            active_cycle = found;
            should_report = true;
        }
    } else if (detector_ready && !cycle_still_valid_locked(&found)) {
        /* Yarış sırasında döngü çözülmüşse aktif kaydı temizle. */
        cycle_active = false;
        memset(&active_cycle, 0, sizeof(active_cycle));
    }
    pthread_mutex_unlock(&detector_lock);

    if (should_report) {
        char msg[512];
        format_cycle_message(&found, ids_copy, msg, sizeof(msg));
        record_cycle();
        log_event(SIZE_MAX, msg);
        printf("%s\n", msg);
        fflush(stdout);
    }
}

void *monitor(void *arg) {
    (void)arg;
    while (!stopping()) {
        scan_once();
        if (!pause_ms(MONITOR_INTERVAL_MS)) {
            break;
        }
    }
    return NULL;
}
