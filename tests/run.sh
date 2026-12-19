set -eu
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
check() {
    ./configcheck "$1" > "$tmp/out"
    test "$(head -1 "$tmp/out")" = "$2"
}
check configs/example.txt '22 12 20 6'
grep -qx 'C3 1 0 2' "$tmp/out"
check configs/experiment1.txt '6 0 60 4'
check configs/experiment2.txt '20 0 60 20'
check configs/experiment3.txt '5 5 60 9'
check configs/experiment4.txt '5 0 60 14'
check configs/experiment5.txt '5 5 60 12'
test "$(grep -c '^C. 1 0 10$' "$tmp/out")" = 6
test "$(grep -c '^C. 0 1 10$' "$tmp/out")" = 2
for extra in 'A[1]' 'P1:1' 'P1>A' 'P99>B' 'C9:0' 't:1' 'A>C9>B>X' 'C4:999999999999999999999'; do
    cp configs/example.txt "$tmp/bad"
    echo "$extra" >> "$tmp/bad"
    if ./configcheck "$tmp/bad"; then exit 1; fi
done
sed 's/t:60/t:1/' configs/experiment3.txt > "$tmp/quick"
timeout 5 ./lifecycle "$tmp/quick" "$tmp/log" "$tmp/test" --demo
if ./lifecycle configs/experiment1.txt "$tmp/log" "$tmp/test" --demo; then exit 1; fi
echo "Testler geçti."
