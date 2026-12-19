#!/bin/sh
set -eu
# Kısa doğrulama koşuları rapor deneylerinin yerine geçmez.
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for i in 1 2 3 4 5; do
    echo "Entegrasyon testi $i"
    sed 's/^t:60$/t:2/' "configs/experiment$i.txt" > "$tmp/$i.txt"
    grep -qx 't:2' "$tmp/$i.txt"
    set --
    expected=0
    if [ "$i" = 3 ]; then
        set -- --demo
        expected=1
    fi
    timeout 8 ./simulator "$tmp/$i.txt" "$tmp/$i.log" "$tmp/$i.csv" "$@"
    test -s "$tmp/$i.log"
    awk -F, -v cycles="$expected" '
        $1=="TOTAL" {
            rows++
            if (NF!=10 || $2<2 || $3<=0 || $4<=0 || $3<$4 || $9!=cycles) bad=1
        }
        END {exit (rows!=1 || bad)}
    ' "$tmp/$i.csv" || { cat "$tmp/$i.csv"; exit 1; }
done
echo "Beş entegrasyon testi geçti."
