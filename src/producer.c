#include "producer.h"
#include "buffer.h"
#include "logger.h"
#include <stdatomic.h>
#include <stdio.h>

/* Üreticiler farklı tamponlara yazsa bile sayaç ortaktır. Atomik artış iki üreticinin aynı sırayı almasını önler. */
static atomic_int next_value = 1;

void *producer(void *arg) {
    Task *task = arg;
    if (!task || !task->cfg || task->index >= task->cfg->count) {
        worker_error();
        return NULL;
    }
    const Worker *worker = &task->cfg->workers[task->index];
    while (!stopping()) {
        /* Üretim aralığı boyunca tampon kilidi tutulmaz. Kapanışta yeni öğe oluşturmayız. */
        if (!pause_ms(worker->ms)) break;
        int value = atomic_fetch_add(&next_value, 1);
        if (!put_item(task->index, worker->output, value)) {
            if (!stopping()) {
                log_event(task->index, "Üretici tamponuna öğe ekleyemedi");
                worker_error();
            }
            break;
        }
    }
    return NULL;
}
