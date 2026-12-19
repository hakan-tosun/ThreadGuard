set -eu
mkdir -p results
dir=$(mktemp -d results/run-XXXXXX)
tmp=$(mktemp -d /tmp/threadguard-run-XXXXXX)
trap 'rm -rf "$tmp"' EXIT
echo "Sonuç dizini $dir"
echo "Günlükler ölçüm sırasında /tmp altında tutulur." > "$dir/terminal.txt"
for i in 1 2 3 4 5; do
    set --
    if [ "$i" = 3 ]; then set -- --demo; fi
    # WSL'de Windows dizinine kopyalama ölçüm tamamlandıktan sonra yapılır.
    if ! timeout 75 ./simulator "configs/experiment$i.txt" "$tmp/$i.log" "$dir/$i.csv" "$@" > "$dir/$i.txt" 2>&1; then
        cat "$dir/$i.txt" >&2
        exit 1
    fi
    cat "$dir/$i.txt" >> "$dir/terminal.txt"
    cat "$dir/$i.txt"
    cp "$tmp/$i.log" "$dir/$i.log"
    test -s "$dir/$i.log"
    test -s "$dir/$i.csv"
    awk -F, -v i="$i" '$1=="TOTAL" {n++; if (NF!=10 || $2<60 || $4<=0 || $9!=(i==3 ? 1 : 0)) bad=1} END {exit (n!=1 || bad)}' "$dir/$i.csv" || {
        echo "Deney $i sonuçlarını kontrol edin." >&2
        exit 1
    }
done
echo "Beş deney tamamlandı. Terminal çıktısı $dir/terminal.txt"
