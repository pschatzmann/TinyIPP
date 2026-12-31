#!/bin/sh
# Decodes pages which were created by Ghostscript and compares the result with
# the decoder of CUPS:
#   run_raster.sh <interop_raster> <cups_raster> <gs> <document>
set -u
dir=$(mktemp -d) || exit 1
trap 'rm -rf "$dir"' EXIT
gzip -dcf "$4" >"$dir/document"
gs=$3

render() { # file, device, color space, bits
  "$gs" -q -dSAFER -dBATCH -dNOPAUSE -r150 -dLastPage=2 -sDEVICE="$2" \
    -dcupsColorSpace="$3" -dcupsBitsPerColor="$4" \
    -sOutputFile="$dir/$1" "$dir/document" >/dev/null 2>&1
}
render black.pwg pwgraster 3 1 &
render gray.pwg pwgraster 18 8 &
wait
render color.pwg pwgraster 19 8 &
render gray.urf appleraster 18 8 &
wait
render color.urf appleraster 19 8

rc=0
for name in black.pwg gray.pwg color.pwg gray.urf color.urf; do
  if "$2" "$dir/$name" "$dir/expected" &&
    INPUT="$dir/$name" OUTPUT="$dir/actual" "$1" &&
    cmp "$dir/actual" "$dir/expected"; then
    echo "$name: ok"
  else
    echo "$name: failed"
    rc=1
  fi
done
exit $rc
