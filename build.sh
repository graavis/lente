#!/bin/bash
# Builds the Mac version of Lente: an Audio Unit, a VST3 and one installer for both. Needs the Xcode command line tools.
#   ./build.sh            build the plug-ins and the installer into build/mac/
#   ./build.sh test       also run the test hosts on what was built, without installing it, and build Steinberg's validator
#   ./build.sh install    also put both in ~/Library/Audio/Plug-Ins, replacing the ones there, and run Apple's auval
#   SDK = folder with the VST3 SDK 3.8.1 repositories as "base", "pluginterfaces" and "public.sdk"; without it, they are fetched into build/sdk
set -euo pipefail
cd "$(dirname "$0")"
B=build/mac; C=$B/root/Lente.component; V=$B/root3/Lente.vst3; O=$B/o; VER=$(sed -n 's/.*LENTE_VERSION "\(.*\)"/\1/p' src/Version.h)
rm -rf "$B"; mkdir -p "$C/Contents/MacOS" "$C/Contents/Resources" "$V/Contents/MacOS" "$V/Contents/Resources" "$B/res" "$O"
if [ -z "${SDK:-}" ]; then
  SDK=$PWD/build/sdk; for r in base pluginterfaces public_sdk; do [ -d "$SDK/${r/_/.}" ] || git -c advice.detachedHead=false clone -q --depth 1 -b v3.8.1_build_84 "https://github.com/steinbergmedia/vst3_$r" "$SDK/${r/_/.}"; done
fi
ARCH="-arch arm64 -arch x86_64 -mmacosx-version-min=11.0"
FLAGS="-std=c++17 -O2 -fobjc-arc -fvisibility=hidden -fvisibility-inlines-hidden $ARCH -DRELEASE=1 -DNDEBUG -D__ASSERT_MACROS_DEFINE_VERSIONS_WITHOUT_UNDERSCORES=0"
FW="-framework AudioToolbox -framework CoreFoundation -framework CoreGraphics -framework QuartzCore -framework IOSurface -framework Cocoa"
P=$SDK/public.sdk/source; TAG=${VER//./_}
COMMON=("$SDK"/base/source/{baseiids,fbuffer,fdebug,fobject,fstreamer,fstring,timer,updatehandler}.cpp "$SDK"/base/thread/source/{fcondition,flock}.cpp
  "$SDK"/pluginterfaces/base/{conststringtable,coreiids,funknown,ustring}.cpp "$P"/common/{commoniids,pluginview}.cpp "$P"/vst/vstinitiids.cpp)
PLUG=("$P"/main/{macmain,pluginfactory,moduleinit}.cpp "$P"/vst/{vstcomponentbase,vstsinglecomponenteffect,vstbus,vstparameters}.cpp)
obj() { local s; for s in "$@"; do echo "$O/$(echo "${s#"$SDK/"}" | tr '/.' '__').o"; done; }
compile() { local s; for s in "$@"; do echo "clang++ $FLAGS -w -I'$SDK' -c '$s' -o '$(obj "$s")' || exit 255"; done | tr '\n' '\0' | xargs -0 -P "$(sysctl -n hw.ncpu)" -n 1 bash -c; }
IFS=. read -r a b c <<< "$VER"
finish() { # bundle, its Info.plist
  sed "s/@VERSION@/$VER/; s/@NUMBER@/$((a << 16 | b << 8 | c))/" "$2" > "$1/Contents/Info.plist"; printf 'BNDL????' > "$1/Contents/PkgInfo"
  cat LICENSE <(echo) THIRD-PARTY-LICENSES.txt > "$1/Contents/Resources/Licenses.txt"
  codesign --force --timestamp=none -s "${SIGN_APP:--}" "$1"; codesign --verify --strict "$1"; lipo -info "$1/Contents/MacOS/Lente"
}
clang++ $FLAGS -Wall -DLENTE_TAG="${TAG}_AU" -bundle src/LenteAU.mm mac/LenteMacView.mm mac/LenteUpdates.mm -o "$C/Contents/MacOS/Lente" $FW
finish "$C" pkg/Info.plist
compile "${COMMON[@]}" "${PLUG[@]}"
clang++ $FLAGS -Wall -I"$SDK" -DLENTE_TAG="${TAG}_VST3" -bundle -Wl,-exported_symbols_list,"$P/main/macexport.exp" vst3/LenteVst3.cpp mac/LenteWindow.mm mac/LenteMacView.mm mac/LenteUpdates.mm \
  $(obj "${COMMON[@]}" "${PLUG[@]}") -o "$V/Contents/MacOS/Lente" $FW
finish "$V" pkg/Info-VST3.plist
chmod 755 pkg/scripts/postinstall # the installer fails if this is not executable
part() { # bundle, folder it goes to, identifier, file, more options. Never looks for a moved copy, and always replaces what is there.
  pkgbuild --root "$(dirname "$1")" --component-plist /dev/stdin --identifier "$3" --version "$VER" --install-location "/Library/Audio/Plug-Ins/$2" "${@:5}" "$B/$4" <<X
<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><array><dict><key>RootRelativeBundlePath</key><string>$(basename "$1")</string><key>BundleIsRelocatable</key><false/><key>BundleIsVersionChecked</key><false/><key>BundleHasStrictIdentifier</key><true/><key>BundleOverwriteAction</key><string>upgrade</string></dict></array></plist>
X
}
part "$C" Components lv.davis.lente.pkg LenteComponent.pkg --scripts pkg/scripts
part "$V" VST3 lv.davis.lente.vst3.pkg LenteVST3.pkg
cp pkg/welcome.html "$B/res/"
productbuild --distribution pkg/distribution.xml --package-path "$B" --resources "$B/res" ${SIGN_PKG:+--sign "$SIGN_PKG"} "$B/Lente-$VER.pkg"
echo "built $B/Lente-$VER.pkg"
case "${1:-}" in
  test)
    clang++ -std=c++17 -fobjc-arc -O1 tools/hosttest.mm -o "$B/hosttest" $FW
    clang++ -std=c++17 -O2 tools/tempotest.cpp -o "$B/tempotest"; "$B/tempotest" > "$B/tempotest.txt" && echo "tempo checks passed" || { grep FAIL "$B/tempotest.txt"; exit 1; }
    LENTE_TEST_LATEST=9.9.9 "$B/hosttest" "$C" "$B" ${OLD:+"$OLD"} 2>&1 | tee "$B/hosttest.txt"
    ! grep -q FAIL "$B/hosttest.txt" && grep -q "^done" "$B/hosttest.txt" || { echo "test host FAILED"; exit 1; }
    HOST=("$P"/common/{memorystream,readfile,commonstringconvert}.cpp "$P"/common/threadchecker_mac.mm "$P"/vst/hosting/module_mac.mm "$P"/vst/hosting/{module,hostclasses,parameterchanges,eventlist,pluginterfacesupport,processdata,connectionproxy,plugprovider}.cpp "$P"/vst/vstpresetfile.cpp "$P"/vst/utility/{stringconvert,testing,vst2persistence}.cpp)
    VALIDATOR=("$P"/vst/moduleinfo/moduleinfoparser.cpp "$P"/vst/hosting/test/*.cpp "$P"/vst/testsuite/*.cpp "$P"/vst/testsuite/*/*.cpp "$SDK"/public.sdk/samples/vst-hosting/validator/source/*.cpp)
    FLAGS=${FLAGS/$ARCH/}; compile "${COMMON[@]}" "$P/main/moduleinit.cpp" "${HOST[@]}" "${VALIDATOR[@]}" # for this Mac only
    clang++ $(obj "${COMMON[@]}" "$P/main/moduleinit.cpp" "${HOST[@]}" "${VALIDATOR[@]}") -o "$B/validator" $FW
    clang++ $FLAGS -Wall -I"$SDK" -x objective-c++ vst3/hosttest.cpp -x none $(obj "${COMMON[@]}" "${HOST[@]}") -o "$B/hosttest3" $FW
    LENTE_TEST_LATEST=9.9.9 "$B/hosttest3" "$V" check; LENTE_TEST_LATEST=9.9.9 "$B/hosttest3" "$V" window 6 ;;
  install)
    D="$HOME/Library/Audio/Plug-Ins"; mkdir -p "$D/Components" "$D/VST3"; rm -rf "$D/Components/Lente.component" "$D/VST3/Lente.vst3"; cp -R "$C" "$D/Components/"; cp -R "$V" "$D/VST3/"; killall -9 AudioComponentRegistrar 2>/dev/null || true
    sleep 5 # macOS needs a moment to notice the new component
    auval -v aufx Lent Dvis > "$B/auval.txt" 2>&1 && echo "installed, auval passed" || { echo "auval FAILED"; tail -40 "$B/auval.txt"; exit 1; } ;;
esac
