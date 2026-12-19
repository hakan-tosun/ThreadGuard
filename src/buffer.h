#ifndef BUFFER_H
#define BUFFER_H
#include "common.h"
bool buffers_init(const Config *cfg);
void buffers_wake(void);
void buffers_destroy(void);
bool put_item(size_t who, int buf, int value);
bool take_item(size_t who, int buf, int *value);
/* Deney 3'te C1 ve C2 tarafından birer kez çağrılır. */
void demo_locks(size_t who, int first);
#endif
