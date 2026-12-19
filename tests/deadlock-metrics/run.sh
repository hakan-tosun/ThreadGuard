#!/bin/sh
set -eu

# Proje kökü: Makefile'ın bulunduğu klasör
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# tests/doubles.c bağlanmaz; gerçek logger, metrics ve deadlock modülleri sınanır.
gcc -std=c11 -D_POSIX_C_SOURCE=200809L -Isrc -Wall -Wextra -Wpedantic -pthread \
    src/logger.c src/metrics.c src/deadlock.c \
    tests/deadlock-metrics/test_deadlock_metrics.c \
    -o "$tmp/test_dm"

TEST_OUT_DIR="$tmp" timeout 15 "$tmp/test_dm"
