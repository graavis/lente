#!/bin/bash
# Builds the Windows version of Lente on Linux: a 64-bit VST3 and its .exe installer.
# Needs: apt install g++-mingw-w64-x86-64-posix nsis
#   SDK = folder with the VST3 SDK 3.8.1 repositories as "base", "pluginterfaces" and "public.sdk" (github.com/steinbergmedia/vst3_*)
#   ./build.sh          build into $OUT (default ../build/win)
#   ./build.sh tests    also build Steinberg's validator and Lente's own test host
set -euo pipefail
cd "$(dirname "$0")"
: "${SDK:?}"; OUT=${OUT:-../build/win}; mkdir -p "$OUT/o"; OUT=$(cd "$OUT" && pwd); O=$OUT/o
VER=$(sed -n 's/.*LENTE_VERSION "\(.*\)"/\1/p' ../src/Version.h)
CXX=x86_64-w64-mingw32-g++-posix
FLAGS="-std=c++17 -O2 -DRELEASE=1 -DNDEBUG -DUNICODE -D_UNICODE -DNOMINMAX -D_WIN32_WINNT=0x0A00 -I$SDK"
LINK="-static -s -Wl,--no-insert-timestamp"

OBJS=()
cc() { # source [flags]: compiled only when something changed
  local o="$O/$(echo "$1" | sed "s|$SDK/||; s|[/.]|_|g").o"; OBJS+=("$o")
  if [ ! -e "$o" ] || [ "$1" -nt "$o" ] || { [ "${1#"$SDK"}" = "$1" ] && [ -n "$(find ../src ../ui ../vst3 . -name '*.h' -newer "$o")" ]; }; then echo "$1 ${2:-}" >> "$O/todo"; fi
}
compile() { [ -e "$O/todo" ] || return 0; xargs -P "$(nproc)" -d '\n' -I{} bash -c 'set -- {}; s=$1; shift; o="'"$O"'/$(echo "$s" | sed "s|'"$SDK"'/||; s|[/.]|_|g").o"; '"$CXX $FLAGS"' "$@" -c "$s" -o "$o" || { rm -f "$o"; exit 255; }' < "$O/todo"; rm "$O/todo"; }
rm -f "$O/todo"

P=$SDK/public.sdk/source; WARN="-Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation -Wno-cast-function-type"
COMMON=("$SDK"/base/source/{baseiids,fbuffer,fdebug,fobject,fstreamer,fstring,timer,updatehandler}.cpp "$SDK"/base/thread/source/{fcondition,flock}.cpp
  "$SDK"/pluginterfaces/base/{conststringtable,coreiids,funknown,ustring}.cpp "$P"/common/{commoniids,pluginview}.cpp "$P"/vst/vstinitiids.cpp)
for f in "${COMMON[@]}"; do cc "$f" -w; done; COMMON_O=("${OBJS[@]}")
for f in "$P"/main/{dllmain,pluginfactory,moduleinit}.cpp "$P"/vst/{vstcomponentbase,vstsinglecomponenteffect,vstbus,vstparameters}.cpp; do cc "$f" -w; done
for f in ../vst3/LenteVst3.cpp LenteWindow.cpp LenteUpdates.cpp; do cc "$f" "$WARN"; done
compile
x86_64-w64-mingw32-windres -DLENTE_NUMBERS="${VER//./,},0" lente.rc "$O/lente.res.o"
B="$OUT/Lente.vst3"; rm -rf "$B"; mkdir -p "$B/Contents/x86_64-win" "$B/Contents/Resources"
$CXX -shared $LINK -o "$B/Contents/x86_64-win/Lente.vst3" "${OBJS[@]}" "$O/lente.res.o" -lole32 -luuid -lgdi32 -luser32 -lwinhttp -lshell32 -ladvapi32
cat ../LICENSE <(echo) ../THIRD-PARTY-LICENSES.txt > "$B/Contents/Resources/Licenses.txt" # update that file when the SDK or the compiler changes
echo "built $B"
$CXX $FLAGS $WARN $LINK -municode -o "$OUT/tidy.exe" tidy.cpp -lshell32 -ladvapi32 -lole32
makensis -V2 -DTIDY="$OUT/tidy.exe" -DVER="$VER" -DBUNDLE="$B" -DOUT="$OUT/Lente $VER Setup.exe" installer.nsi; echo "built $OUT/Lente $VER Setup.exe"

if [ "${1:-}" = tests ]; then
  H=("$P"/common/{memorystream,readfile,commonstringconvert,threadchecker_win32}.cpp "$P"/vst/hosting/{module_win32,module,hostclasses,parameterchanges,eventlist,pluginterfacesupport,processdata,connectionproxy,plugprovider}.cpp "$P"/vst/vstpresetfile.cpp "$P"/vst/utility/{stringconvert,testing,vst2persistence}.cpp)
  OBJS=(); for f in "${H[@]}"; do cc "$f" -w; done; HOST_O=("${COMMON_O[@]}" "${OBJS[@]}")
  OBJS=(); for f in "$P"/main/moduleinit.cpp "$P"/vst/moduleinfo/moduleinfoparser.cpp "$P"/vst/hosting/test/*.cpp "$P"/vst/testsuite/*.cpp "$P"/vst/testsuite/*/*.cpp "$SDK"/public.sdk/samples/vst-hosting/validator/source/*.cpp; do cc "$f" -w; done; VAL_O=("${OBJS[@]}")
  OBJS=(); cc ../vst3/hosttest.cpp "$WARN"; TEST_O=("${OBJS[@]}")
  compile
  $CXX $LINK -municode -o "$OUT/validator.exe" "${HOST_O[@]}" "${VAL_O[@]}" -lole32 -luuid -lshell32 -luser32
  $CXX $LINK -o "$OUT/hosttest.exe" "${HOST_O[@]}" "${TEST_O[@]}" -lole32 -luuid -lshell32 -luser32 -lgdi32
  echo "built the tests"
fi
