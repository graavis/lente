#!/bin/bash
# Builds the Linux version of Lente: a 64-bit VST3 and a .tar.gz with its installer.
# Needs: apt install g++ libxcb1-dev (g++ 11 or later). Build on Ubuntu 22.04 for a version that also runs on older systems.
#   SDK = folder with the VST3 SDK 3.8.1 repositories as "base", "pluginterfaces" and "public.sdk" (github.com/steinbergmedia/vst3_*)
#   ./build.sh          build into $OUT (default ../build/linux)
#   ./build.sh tests    also build Steinberg's validator and Lente's own test host
set -euo pipefail
cd "$(dirname "$0")"
: "${SDK:?}"; OUT=${OUT:-../build/linux}; mkdir -p "$OUT/o"; OUT=$(cd "$OUT" && pwd); O=$OUT/o
VER=$(sed -n 's/.*LENTE_VERSION "\(.*\)"/\1/p' ../src/Version.h)
CXX=${CXX:-g++}; WARN="-Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation"
# The C++ library goes inside, and nothing but the three VST3 functions is visible, so Lente cannot clash with what the music app uses.
FLAGS="-std=c++17 -O2 -fPIC -fvisibility=hidden -fvisibility-inlines-hidden -DRELEASE=1 -DNDEBUG -I$SDK"; LINK="-static-libstdc++ -static-libgcc -s"

P=$SDK/public.sdk/source
COMMON=("$SDK"/base/source/{baseiids,fbuffer,fdebug,fobject,fstreamer,fstring,timer,updatehandler}.cpp "$SDK"/base/thread/source/{fcondition,flock}.cpp
  "$SDK"/pluginterfaces/base/{conststringtable,coreiids,funknown,ustring}.cpp "$P"/common/{commoniids,pluginview}.cpp "$P"/vst/vstinitiids.cpp)
PLUG=("$P"/main/{linuxmain,pluginfactory,moduleinit}.cpp "$P"/vst/{vstcomponentbase,vstsinglecomponenteffect,vstbus,vstparameters}.cpp ../vst3/LenteVst3.cpp LenteWindow.cpp LenteUpdates.cpp)
HOST=("$P"/common/{memorystream,readfile,commonstringconvert,threadchecker_linux}.cpp "$P"/vst/hosting/{module_linux,module,hostclasses,parameterchanges,eventlist,pluginterfacesupport,processdata,connectionproxy,plugprovider}.cpp "$P"/vst/vstpresetfile.cpp "$P"/vst/utility/{stringconvert,testing,vst2persistence}.cpp)
VALIDATOR=("$P"/main/moduleinit.cpp "$P"/vst/moduleinfo/moduleinfoparser.cpp "$P"/vst/hosting/test/*.cpp "$P"/vst/testsuite/*.cpp "$P"/vst/testsuite/*/*.cpp "$SDK"/public.sdk/samples/vst-hosting/validator/source/*.cpp)

obj() { local s; for s in "$@"; do echo "$O/$(echo "${s#"$SDK/"}" | tr '/.' '__').o"; done; }
compile() { # only what changed
  local s o w; for s in "$@"; do o=$(obj "$s"); w=$WARN; [ "${s#"$SDK"}" = "$s" ] || w=-w
    if [ ! -e "$o" ] || [ "$s" -nt "$o" ] || { [ "$w" != -w ] && [ -n "$(find ../src ../ui ../vst3 -name '*.h' -newer "$o")" ]; }; then echo "$CXX $FLAGS $w -c '$s' -o '$o' || { rm -f '$o'; exit 255; }"; fi
  done | xargs -r -P "$(nproc)" -d '\n' -I{} bash -c '{}'
}
compile "${COMMON[@]}" "${PLUG[@]}"
D="$OUT/Lente-$VER-Linux"; B="$D/Lente.vst3"; rm -rf "$D"; mkdir -p "$B/Contents/x86_64-linux" "$B/Contents/Resources"
printf '{ global: ModuleEntry; ModuleExit; GetPluginFactory; local: *; };\n' > "$O/exports"
$CXX -shared $LINK -Wl,--version-script="$O/exports" -Wl,-z,defs -Wl,--as-needed -o "$B/Contents/x86_64-linux/Lente.so" $(obj "${COMMON[@]}" "${PLUG[@]}") -lxcb
cat ../LICENSE <(echo) ../THIRD-PARTY-LICENSES.txt > "$B/Contents/Resources/Licenses.txt" # update that file when the SDK or the compiler changes
install -m 755 install.sh "$D/"; sed "s/@VERSION@/$VER/" README.txt > "$D/README.txt"
tar -C "$OUT" --owner=0 --group=0 --sort=name -czf "$OUT/Lente-$VER-Linux.tar.gz" "Lente-$VER-Linux"; echo "built $OUT/Lente-$VER-Linux.tar.gz"
echo "needs glibc $(objdump -T "$B/Contents/x86_64-linux/Lente.so" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1 | cut -d_ -f2) or later, and:$(objdump -p "$B/Contents/x86_64-linux/Lente.so" | awk '/NEEDED/{printf " " $2}')"

if [ "${1:-}" = tests ]; then
  compile "${HOST[@]}" "${VALIDATOR[@]}" ../vst3/hosttest.cpp
  $CXX $LINK -o "$OUT/validator" $(obj "${COMMON[@]}" "${HOST[@]}" "${VALIDATOR[@]}") -ldl -lpthread
  $CXX $LINK -o "$OUT/hosttest" $(obj "${COMMON[@]}" "${HOST[@]}" ../vst3/hosttest.cpp) -lxcb -ldl -lpthread
  echo "built the tests"
fi
