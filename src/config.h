#ifndef CONFIG_H
#define CONFIG_H
#include "common.h"
/* Hatalar stderr'e yazılır. Başarısızlıkta çıktı kullanılmaz. */
bool load_config(const char *path, Config *cfg);
#endif
