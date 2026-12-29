#!/bin/bash
# Builds Lente.component and its installer. Needs the Xcode command line tools.
#   ./build.sh            build the component and the installer into build/
#   ./build.sh test       also run the test host on what was built, without installing it
#   ./build.sh install    also put it in ~/Library/Audio/Plug-Ins/Components, replacing the one there, and run Apple's auval on it
set -euo pipefail
cd "$(dirname "$0")"
B=build/mac; C=$B/root/Lente.component; VER=$(sed -n 's/.*LENTE_VERSION "\(.*\)"/\1/p' src/Version.h)
rm -rf "$B"; mkdir -p "$C/Contents/MacOS" "$C/Contents/Resources" "$B/res"
FLAGS="-std=c++17 -O2 -fobjc-arc -fvisibility=hidden -arch arm64 -arch x86_64 -mmacosx-version-min=11.0 -Wall"
FW="-framework AudioToolbox -framework CoreFoundation -framework CoreGraphics -framework QuartzCore -framework IOSurface -framework Cocoa"
clang++ $FLAGS -bundle src/LenteAU.mm -o "$C/Contents/MacOS/Lente" $FW
IFS=. read -r a b c <<< "$VER"; sed "s/@VERSION@/$VER/; s/@NUMBER@/$((a << 16 | b << 8 | c))/" pkg/Info.plist > "$C/Contents/Info.plist"; printf 'BNDL????' > "$C/Contents/PkgInfo"
cat LICENSE <(echo) THIRD-PARTY-LICENSES.txt > "$C/Contents/Resources/Licenses.txt"
chmod 755 pkg/scripts/postinstall # the installer fails if this is not executable
codesign --force --timestamp=none -s "${SIGN_APP:--}" "$C"; codesign --verify --strict "$C"
pkgbuild --root "$B/root" --component-plist /dev/stdin --scripts pkg/scripts --identifier lv.davis.lente.pkg --version "$VER" \
  --install-location /Library/Audio/Plug-Ins/Components "$B/LenteComponent.pkg" <<P
<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><array><dict><key>RootRelativeBundlePath</key><string>Lente.component</string><key>BundleIsRelocatable</key><false/><key>BundleIsVersionChecked</key><false/><key>BundleHasStrictIdentifier</key><true/><key>BundleOverwriteAction</key><string>upgrade</string></dict></array></plist>
P
cp pkg/welcome.html "$B/res/"
productbuild --distribution pkg/distribution.xml --package-path "$B" --resources "$B/res" ${SIGN_PKG:+--sign "$SIGN_PKG"} "$B/Lente-$VER.pkg"
echo "built $B/Lente-$VER.pkg"; lipo -info "$C/Contents/MacOS/Lente"
case "${1:-}" in
  test)
    clang++ -std=c++17 -fobjc-arc -O1 tools/hosttest.mm -o "$B/hosttest" $FW
    clang++ -std=c++17 -O2 tools/tempotest.cpp -o "$B/tempotest"; "$B/tempotest" > "$B/tempotest.txt" && echo "tempo checks passed" || { grep FAIL "$B/tempotest.txt"; exit 1; }
    LENTE_TEST_LATEST=9.9.9 "$B/hosttest" "$C" "$B" ${OLD:+"$OLD"} 2>&1 | tee "$B/hosttest.txt"
    ! grep -q FAIL "$B/hosttest.txt" && grep -q "^done" "$B/hosttest.txt" || { echo "test host FAILED"; exit 1; } ;;
  install)
    D="$HOME/Library/Audio/Plug-Ins/Components"; mkdir -p "$D"; rm -rf "$D/Lente.component"; cp -R "$C" "$D/"; killall -9 AudioComponentRegistrar 2>/dev/null || true
    sleep 5 # macOS needs a moment to notice the new component
    auval -v aufx Lent Dvis > "$B/auval.txt" 2>&1 && echo "installed, auval passed" || { echo "auval FAILED"; tail -40 "$B/auval.txt"; exit 1; } ;;
esac
