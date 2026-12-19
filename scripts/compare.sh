#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
make simulator
mkdir -p results
out=$(mktemp -d results/compare-XXXXXX)
tmp=$(mktemp -d /tmp/threadguard-XXXXXX)
trap 'rm -rf "$tmp"' EXIT
echo "Sonuç dizini $out"
# Yalnız olay günlüğünün konumu değişir.
n=0
for site in windows linux linux windows; do
    n=$((n+1))
    log="$out/$n.log"
    if [ "$site" = linux ]; then log="$tmp/$n.log"; fi
    echo "$n / $site"
    timeout 80 ./simulator configs/experiment2.txt "$log" "$out/$n-$site.csv" | tee "$out/$n-$site.txt"
    if [ "$site" = linux ]; then cp "$log" "$out/$n.log"; fi
done
# Kasıtlı ters kilit sırası kullanılmadan normal çalışma kontrolü.
sed 's/^t:60$/t:5/' configs/experiment2.txt > "$tmp/race.txt"
timeout 90 valgrind --tool=helgrind --error-exitcode=42 --log-file="$out/helgrind.txt" \
    ./simulator "$tmp/race.txt" "$tmp/race.log" "$out/race.csv" || {
    tail -n 12 "$out/helgrind.txt"; exit 1;
}
tail -n 5 "$out/helgrind.txt"
