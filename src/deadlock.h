#ifndef DEADLOCK_H
#define DEADLOCK_H
#include "common.h"
bool detector_init(const Config *cfg);
void detector_destroy(void);
typedef enum { WANT, HELD, RELEASE, CANCEL, EMPTY_WAIT, FULL_WAIT, RESUME } LockEvent;
void track(size_t who, int buf, LockEvent event);
void *monitor(void *arg); /* const Config * */
#endif
