CC = gcc
CPPFLAGS += -Isrc -D_POSIX_C_SOURCE=200809L
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -O2 -pthread
LDLIBS += -pthread
CORE = src/main.c src/config.c
TEAM = src/producer.c src/consumer.c src/buffer.c src/logger.c src/metrics.c src/deadlock.c
HEADERS = $(wildcard src/*.h)
.PHONY: all test clean experiments
ifeq ($(words $(wildcard $(TEAM))),6)
all: simulator
else
all: configcheck lifecycle
	@echo "Ekip modülleri eksik. Yalnız test araçları derlendi."
endif

simulator: $(CORE) $(TEAM) $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE) $(TEAM) -o $@ $(LDLIBS)

configcheck: tests/check.c src/config.c $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/check.c src/config.c -o $@ $(LDLIBS)

lifecycle: tests/doubles.c $(CORE) $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CORE) tests/doubles.c -o $@ $(LDLIBS)

test: configcheck lifecycle
	sh tests/run.sh
ifeq ($(words $(wildcard $(TEAM))),6)
	$(MAKE) simulator
	sh tests/thread-system/run.sh
	sh tests/deadlock-metrics/run.sh
	sh tests/integration.sh
endif

experiments: simulator
	sh scripts/experiments.sh

clean:
	$(RM) configcheck lifecycle simulator
