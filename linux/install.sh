#!/bin/sh
# Installs Lente for you alone, in ~/.vst3, in place of any Lente that is already there. No administrator rights needed.
#   ./install.sh            install or update
#   ./install.sh remove     remove
set -eu
from=$(cd "$(dirname "$0")" && pwd)/Lente.vst3; dir=${HOME:?}/.vst3; to=$dir/Lente.vst3
if [ "${1:-}" = remove ]; then rm -rf "$to"; echo "Lente is removed."; exit 0; fi
[ "$(uname -m)" = x86_64 ] || { echo "Lente needs a 64-bit Intel or AMD computer; this one is $(uname -m)."; exit 1; }
[ -f "$from/Contents/x86_64-linux/Lente.so" ] || { echo "Lente.vst3 should be next to this script. Unpack the whole download first."; exit 1; }
mkdir -p "$dir"; rm -rf "$to.new"; cp -R "$from" "$to.new"; rm -rf "$to"; mv "$to.new" "$to"
echo "Lente is installed in $to"
for other in /usr/lib/vst3/Lente.vst3 /usr/local/lib/vst3/Lente.vst3; do [ ! -e "$other" ] || echo "There is another Lente in $other. Remove that one, or your music app may open it instead."; done
echo "Restart your music app. If Lente is missing there, rescan plug-ins."
