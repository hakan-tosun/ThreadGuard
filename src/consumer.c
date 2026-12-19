#include "consumer.h"
#include "buffer.h"
#include "logger.h"
#include <stdio.h>
#include <string.h>

void *consumer(void *arg) {
    Task *task = arg;
    if (!task || !task->cfg || task->index >= task->cfg->count) {
        worker_error();
        return NULL;
    }
    const Worker *worker = &task->cfg->workers[task->index];
    /* Yalnız deney 3 için seçilen iki aktarıcı, normal döngüye girmeden önce ters kilit sırasını dener. */
    if (task->demo && worker->output != NONE) {
        if (!strcmp(worker->id, "C1") && worker->input == A && worker->output == B)
            demo_locks(task->index, A);
        else if (!strcmp(worker->id, "C2") && worker->input == B && worker->output == A)
            demo_locks(task->index, B);
    }
    while (!stopping()) {
        int value;
        if (!take_item(task->index, worker->input, &value)) {
            if (!stopping()) {
                log_event(task->index, "Tüketici tampondan öğe alamadı");
                worker_error();
            }
            break;
        }
        /* Kaynak kilidi çıkarma sırasında bırakıldı. İşleme ve hedefe yazma kaynak tamponu kilitlemez. */
        if (!pause_ms(worker->ms)) break;
        if (worker->output != NONE && !put_item(task->index, worker->output, value)) {
            if (!stopping()) {
                log_event(task->index, "Tüketici dönüştürdüğü öğeyi hedef tampona ekleyemedi");
                worker_error();
            }
            break;
        }
    }
    return NULL;
}
