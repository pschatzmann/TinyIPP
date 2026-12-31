#!/bin/sh
# Converts pages which were created by Ghostscript to PDF, and compares the
# images in the PDF (extracted with poppler) with the decoder of CUPS:
#   run_pdf.sh <interop_pdf> <cups_raster> <gs> <pdfimages> <pdfinfo> <document>
set -u
dir=$(mktemp -d) || exit 1
trap 'rm -rf "$dir"' EXIT
gzip -dcf "$6" >"$dir/document"
convert=$1 cups=$2 gs=$3 images=$4 info=$5

check() { # name, device, color space, bits
  "$gs" -q -dSAFER -dBATCH -dNOPAUSE -r150 -dLastPage=2 -sDEVICE="$2" \
    -dcupsColorSpace="$3" -dcupsBitsPerColor="$4" \
    -sOutputFile="$dir/$1" "$dir/document" >/dev/null 2>&1
  # pdfimages writes gray images as RGB
  if "$cups" "$dir/$1" "$dir/$1.expected" rgb &&
    INPUT="$dir/$1" OUTPUT="$dir/$1.pdf" "$convert" &&
    "$images" "$dir/$1.pdf" "$dir/$1-image" &&
    cat "$dir/$1"-image* >"$dir/$1.actual" &&
    cmp "$dir/$1.actual" "$dir/$1.expected" &&
    # 1240 x 1754 pixels with 150 dpi
    "$info" "$dir/$1.pdf" 2>&1 | tee "$dir/$1.info" | grep -q "595.2 x 841.92" &&
    grep -q "^Pages: *2$" "$dir/$1.info" && ! grep -qi error "$dir/$1.info"; then
    echo "$1: ok"
  else
    echo "$1: failed"
    touch "$dir/failed"
  fi
}
check black.pwg pwgraster 3 1 &
check gray.pwg pwgraster 18 8 &
wait
check color.pwg pwgraster 19 8 &
check color.urf appleraster 19 8 &
wait
[ ! -e "$dir/failed" ]
