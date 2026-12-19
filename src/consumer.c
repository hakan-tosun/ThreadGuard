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
