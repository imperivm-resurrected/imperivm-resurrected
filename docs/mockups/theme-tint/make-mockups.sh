#!/bin/sh
# Builds the mockup sheets of the brand tint: mockup, not the game.
# It runs the DLL's own src/ui/brandtint.cpp (through tint_tool.cpp, natively with g++), not a copy of the algorithm.
# Needs g++ and ImageMagick (magick). Run from the repository root: sh docs/mockups/theme-tint/make-mockups.sh
set -e
here=docs/mockups/theme-tint
tmp=$(mktemp -d)
g++ -std=c++17 -O2 -I src "$here/tint_tool.cpp" src/ui/brandtint.cpp -o "$tmp/tool"
magick mod/brand/isotype.png -depth 8 bgra:"$tmp/iso.bgra"
magick mod/brand/logotype-light.png -depth 8 bgra:"$tmp/logo.bgra"
BG='#121110'
accents="c4161c:brand_red c9a05a:bronze_(Caesar) d4af37:gold 3a6fd8:blue 3fa34d:green 8a4fd0:purple e07020:orange 20b0c0:cyan dcdcdc:white_grey"
cell() { # name hex
	"$tmp/tool" tint "$tmp/iso.bgra" 480 443 "$2" "$tmp/i_$1.bgra"
	"$tmp/tool" tint "$tmp/logo.bgra" 960 212 "$2" "$tmp/l_$1.bgra"
	magick -size 480x443 -depth 8 bgra:"$tmp/i_$1.bgra" -resize 50% "$tmp/i_$1.png"
	magick -size 960x212 -depth 8 bgra:"$tmp/l_$1.bgra" -resize 50% "$tmp/l_$1.png"
	label=$(echo "$1" | tr _ ' ')
	magick -size 150x221 xc:"$BG" -fill "#$2" -draw "rectangle 20,40 60,80" -fill '#d9d6cf' -pointsize 15 -gravity NorthWest -annotate +20+95 "$label" -annotate +20+115 "#$2" "$tmp/t_$1.png"
	magick "$tmp/t_$1.png" \( "$tmp/i_$1.png" -background "$BG" -gravity center -extent 240x221 \) \( "$tmp/l_$1.png" -background "$BG" -gravity center -extent 480x221 \) +append "$tmp/row_$1.png"
}
rows=""
for a in $accents; do
	hex=${a%%:*}; name=${a#*:}
	cell "$name" "$hex"
	rows="$rows $tmp/row_$name.png"
done
magick $rows -background "$BG" -append -gravity North -background "$BG" -splice 0x30 \
	-fill '#9e9b94' -pointsize 16 -gravity NorthWest -annotate +10+6 'mockup, not the game: brand art tinted by src/ui/brandtint.cpp (first row = brand red, untouched)' \
	+repage -depth 8 -define png:compression-level=9 "$here/sheet-all-accents.png"
rm -rf "$tmp"
