#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
bin="${TMPDIR:-/tmp}/thread-system-check-$$"
trap 'rm -f "$bin"' EXIT HUP INT TERM
gcc -std=c11 -D_POSIX_C_SOURCE=200809L -Isrc -Wall -Wextra -Wpedantic -pthread \
  tests/thread-system/check.c src/buffer.c src/producer.c src/consumer.c -o "$bin"
timeout 20s "$bin"
