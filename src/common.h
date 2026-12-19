#ifndef COMMON_H
#define COMMON_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { NONE = -1, A = 0, B = 1, LIMIT = 128 };
typedef struct {
    char id[16];
    int input, output; /* NONE girdisi üretici, NONE çıktısı son tüketici */
    unsigned ms;
} Worker;

typedef struct {
    unsigned capacity[2], seconds;
    size_t count;
    Worker workers[LIMIT];
} Config;

/* main bu nesneleri tüm iş parçacıkları sonlanana dek yaşatır. */
typedef struct {
    const Config *cfg;
    size_t index;
    bool demo;
} Task;

bool stopping(void);
void request_stop(void);
void worker_error(void);
bool pause_ms(unsigned ms); /* Durdurma istenirse false döner. */
uint64_t now_ns(void);
#endif
