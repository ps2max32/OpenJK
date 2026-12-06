#!/bin/sh
# ps2tex.pk3, the PS2's paletted textures (<name>.p8), made with quake3's
# ps2conv. ps2conv reads .tga and .jpg only; Jedi Academy has .png too, so
# those go into a pk3 of .tga first (lossless), beside the game's pk3s.
# Usage: mkps2tex.sh BASEDIR OUT.pk3 [PS2CONV]  (BASEDIR: the game's base/)
set -e
base=$1 out=$2
here=$(cd "$(dirname "$0")" && pwd)
conv=${3:-$here/../../../../../build/games/quake3/ps2conv/ps2conv}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for p in "$base"/*.pk3; do
	case $(basename "$p") in ps2tex.pk3) continue ;; esac
	ln -s "$(cd "$(dirname "$p")" && pwd)/$(basename "$p")" "$tmp/"
	python3 -I "$here/png2tga.py" "$p" "$tmp/zz-png-$(basename "$p")"
done
"$conv" pak "$out" "$tmp" 128
