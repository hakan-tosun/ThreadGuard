#ifndef LOGGER_H
#define LOGGER_H
#include "common.h"
bool logger_init(const char *path);
void logger_destroy(void);
void log_event(size_t who, const char *message);
#endif
