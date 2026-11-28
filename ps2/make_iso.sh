#!/bin/sh
# Package the compiled PS2 program with a raw 2352-byte game data track.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
disc=${1:-1}
case "$disc" in 1|2) ;; *) echo 'expected disc number 1 or 2' >&2; exit 1 ;; esac
if [ "$#" -ge 2 ]; then
    track=$2
else
    set -- "$root"/disc/DISC"$disc"/*/*"(Track 1).bin"
    [ "$#" = 1 ] || { echo 'specify a single data track' >&2; exit 1; }
    track=$1
fi
[ -f "$track" ] || { echo "Missing data track: $track" >&2; exit 1; }
"$root/ps2/build.sh" DISC="$disc" elf
out=$root/build/ps2/DISC$disc
work=$(mktemp -d "$out/.iso.XXXXXX")
trap 'rm -rf "$work"' EXIT
printf 'BOOT2 = cdrom0:\\BOOT.ELF;1\r\nVER = 1.00\r\nVMODE = NTSC\r\n' > "$work/SYSTEM.CNF"
mkisofs -quiet -iso-level 1 -V "BIO2_PS2_DISC$disc" -o "$work/game.iso" -graft-points \
    "BOOT.ELF=$out/bio2.elf" "SYSTEM.CNF=$work/SYSTEM.CNF" "DISC.BIN=$track"
image=$root/build/ps2/bio2-disc$disc.iso
mv "$work/game.iso" "$image"
echo "$image"
