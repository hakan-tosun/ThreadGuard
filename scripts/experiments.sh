set -eu
mkdir -p results
dir=$(mktemp -d results/run-XXXXXX)
echo "Sonuç dizini $dir"
for i in 1 2 3 4 5; do
    set --
    if [ "$i" = 3 ]; then set -- --demo; fi
    timeout 75 ./simulator "configs/experiment$i.txt" "$dir/$i.log" "$dir/$i.csv" "$@"
    test -s "$dir/$i.log"
    test -s "$dir/$i.csv"
done
