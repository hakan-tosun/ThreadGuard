#ifndef METRICS_H
#define METRICS_H
#include "common.h"
bool metrics_init(const Config *cfg);
void metrics_destroy(void);
void record_item(size_t who, int buf, bool produced);
void record_wait(size_t who, uint64_t ns);
void record_cycle(void);
/* Tüm join işlemlerinden sonra CSV yazılır. */
bool metrics_save(const char *path, uint64_t elapsed_ns);
#endif
