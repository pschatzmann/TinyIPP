#!/bin/sh
# Checks the client with the printer simulation of CUPS:
#   run_ippeveprinter.sh <interop_client> <ippeveprinter> <document>
set -u
dir=$(mktemp -d) || exit 1
port=$((50000 + $$ % 10000))
# "off" disables the announcement in the network
"$2" -p "$port" -r off -k -d "$dir" -f application/pdf "TinyIPP Test" >"$dir/printer.log" 2>&1 &
pid=$!
trap 'kill $pid 2>/dev/null; wait $pid 2>/dev/null; rm -rf "$dir"' EXIT

n=0
# the installed document might be compressed
gzip -dcf "$3" >"$dir/document"
export PRINTER="ipp://127.0.0.1:$port/ipp/print" DOCUMENT="$dir/document" FORMAT=application/pdf
until "$1" >"$dir/client.log" 2>&1; do
  n=$((n + 1))
  if [ $n -gt 5 ] || ! grep -q "Could not connect" "$dir/client.log"; then
    cat "$dir/client.log" "$dir/printer.log"
    exit 1
  fi
  sleep 1
done
cat "$dir/client.log"
# both jobs must be identical to the document
count=0
for file in "$dir"/*.pdf; do
  cmp "$file" "$dir/document" || exit 1
  count=$((count + 1))
done
[ $count -eq 2 ] || { echo "$count files instead of 2"; ls "$dir"; exit 1; }
