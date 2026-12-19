#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
make simulator
mkdir -p results
dir=$(mktemp -d results/check-XXXXXX)
echo "Bellek kontrolü ve terminal çıktısı $dir içinde"
sed 's/^t:60$/t:3/' configs/experiment3.txt > "$dir/demo.txt"
timeout 60 valgrind --leak-check=full --show-leak-kinds=all \
    --errors-for-leak-kinds=definite,indirect,possible --error-exitcode=42 \
    ./simulator "$dir/demo.txt" "$dir/demo.log" "$dir/demo.csv" --demo \
    2>&1 | tee "$dir/valgrind.txt"
# Performans deneylerinde Valgrind ölçümleri etkilemesin.
make experiments 2>&1 | tee "$dir/terminal.txt"
echo "Beş deney tamamlandı. Terminal çıktısı $dir/terminal.txt"
