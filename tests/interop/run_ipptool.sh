#!/bin/sh
# Checks the server with a test file of CUPS:
#   run_ipptool.sh <interop_server> <ipptool> <test file> <document> <mime type>
set -u
dir=$(mktemp -d) || exit 1
port=$((40000 + $$ % 10000))
PORT=$port OUTPUT="$dir/printed" "$1" >"$dir/server.log" 2>&1 &
pid=$!
trap 'kill $pid 2>/dev/null; wait $pid 2>/dev/null; rm -rf "$dir"' EXIT

uri="ipp://localhost:$port/ipp/print"
n=0
until "$2" -T 2 -q "$uri" get-printer-attributes.test >/dev/null 2>&1; do
  n=$((n + 1))
  if [ $n -gt 20 ] || ! kill -0 $pid 2>/dev/null; then
    echo "The server does not respond"
    cat "$dir/server.log"
    exit 1
  fi
  sleep 0.2
done
"$2" -tI -T 20 -d "filetype=$5" -f "$4" "$uri" "$3"
rc=$?
# The printed data must start with the document. Some installations provide it
# compressed with gzip: ipptool sends the uncompressed data.
gzip -dcf "$4" >"$dir/document"
size=$(wc -c <"$dir/document")
if ! head -c "$size" "$dir/printed" | cmp - "$dir/document"; then rc=1; fi
exit $rc
