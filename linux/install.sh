#!/bin/sh
# Installs Lente for you alone, in ~/.vst3, in place of any Lente that is already there. No administrator rights needed,
# unless an older copy has to be removed from a folder that belongs to the whole computer.
#   ./install.sh            install or update
#   ./install.sh remove     remove
set -eu
from=$(cd "$(dirname "$0")" && pwd)/Lente.vst3; dir=${HOME:?}/.vst3; to=$dir/Lente.vst3
if [ "${1:-}" = remove ]; then rm -rf "${to:?}"; echo "Lente is removed."; exit 0; fi
[ "$(uname -m)" = x86_64 ] || { echo "Lente needs a 64-bit Intel or AMD computer; this one is $(uname -m)."; exit 1; }
[ -f "$from/Contents/x86_64-linux/Lente.so" ] || { echo "Lente.vst3 should be next to this script. Unpack the whole download first."; exit 1; }
mkdir -p "$dir"; rm -rf "${to:?}.new"; cp -R "$from" "$to.new"; rm -rf "${to:?}"; mv "$to.new" "$to"
echo "Lente is installed in $to"

# Older copies elsewhere. What counts is Lente's plug-in ID inside the file, in four parts, not what the file is called.
is_lente() { for part in '7Z\034n' 'bO\235\013' '\030}>\234' 'tneL'; do LC_ALL=C grep -qaF "$(printf "$part")" "$1" || return 1; done; }
found=$(mktemp); trap 'rm -f "${found:?}"' EXIT; left=
for d in "$dir" /usr/lib/vst3 /usr/lib64/vst3 /usr/local/lib/vst3 /usr/local/lib64/vst3; do
  [ ! -d "$d" ] || find "$d/" -type f -name '*.so' -size -16384 2>/dev/null || true # in blocks of 512 bytes: no Lente was ever larger than 2 MB
done | sed 's|//*|/|g' > "$found"
while IFS= read -r so <&3; do
  case $so in "$to"/*) continue;; *.vst3/Contents/*-linux/*.so) old=${so%/Contents/*};; *) old=$so;; esac
  [ -e "$so" ] && is_lente "$so" || continue
  rm -rf "${old:?}" 2>/dev/null || true
  if [ -e "$old" ] && command -v sudo > /dev/null && { [ -t 0 ] || sudo -n true 2>/dev/null; }; then echo "Removing an older Lente in $old, which may need your password."; sudo rm -rf "${old:?}" || true; fi
  if [ -e "$old" ]; then left=1; echo "There is still an older Lente in $old. Remove that one, or your music app may open it instead."; else echo "Removed an older Lente in $old"; fi
done 3< "$found"

# Presets that music apps saved under the old maker name. Never replaces one that is already there.
move() { # from, to
  mkdir -p "$2"; for f in "$1"/* "$1"/.[!.]*; do
    [ -e "$f" ] || [ -L "$f" ] || continue; t=$2/${f##*/}
    if [ -d "$f" ] && [ ! -L "$f" ] && [ -d "$t" ]; then (move "$f" "$t"); elif [ ! -e "$t" ] && [ ! -L "$t" ]; then mv "$f" "$t"; fi
  done; rmdir "${1:?}" 2>/dev/null || true
}
for maker in Davis Dāvis; do
  p=$dir/presets/$maker; [ -d "$p/Lente" ] || continue
  move "$p/Lente" "$dir/presets/internetadraugi/Lente"; rmdir "${p:?}" 2>/dev/null || true; echo "Your presets are now in $dir/presets/internetadraugi/Lente"
done
echo "Restart your music app. If Lente is missing there, rescan plug-ins."
[ -z "$left" ]
