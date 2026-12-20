#!/bin/bash
set -euo pipefail

root=$(pwd)
build="$root/build-macos-arm64-qt-vulkan"
stage=${MAC_STAGE:-$(mktemp -d)}
app="$stage/Open Midgard.app"
contents="$app/Contents"
frameworks="$contents/Frameworks"
resources="$contents/Resources"
exe="$contents/MacOS/open-midgard"
icd="$resources/vulkan/icd.d/MoltenVK_icd.json"
loader=$(brew --prefix vulkan-loader)
molten=$(brew --prefix molten-vk)
asset=open-midgard-macos-arm64-experimental.dmg
out="$build/release"
deploy() {
    mkdir -p "$out"
    ditto "$build/open-midgard.app" "$app"
    mkdir -p "$frameworks" "$(dirname "$icd")" "$resources/licenses"

    # Package the driver separately from the Vulkan loader. Resolve its manifest
    # relative to Contents/Resources/vulkan/icd.d even after the app is moved.
    cp -L "$loader/lib/libvulkan.1.dylib" "$molten/lib/libMoltenVK.dylib" "$frameworks/"
    chmod u+w "$frameworks/"*.dylib
    for lib in libvulkan.1.dylib libMoltenVK.dylib; do
        install_name_tool -id "@rpath/$lib" "$frameworks/$lib"
    done
    cp "$(brew --prefix)/etc/vulkan/icd.d/MoltenVK_icd.json" "$icd"
    chmod u+w "$icd"
    plutil -replace ICD.library_path -string '../../../Frameworks/libMoltenVK.dylib' "$icd"
    plutil -convert json "$icd"
    old=$(otool -L "$exe" | awk '/libvulkan.*dylib/ {print $1; exit}')
    if [[ -n "$old" ]]; then
        install_name_tool -change "$old" '@executable_path/../Frameworks/libvulkan.1.dylib' "$exe"
    fi

    # CMake's post-build copy is beside the executable. Keep non-code
    # files out of Contents/MacOS before Qt scans and signs the bundle.
    mv "$contents/MacOS/LICENSE-lz4.txt" "$resources/licenses/"
    # macdeployqt recursively copies everything under an imported directory.
    # Give it a module tree containing only the imports used by our QML.
    imports=$(mktemp -d)
    scanner=$(qmake -query QT_INSTALL_LIBEXECS)/qmlimportscanner
    if [[ ! -x "$scanner" ]]; then
        scanner=$(find "$(brew --prefix qtdeclarative)/" -name qmlimportscanner -type f -print -quit)
    fi
    python3 .github/scripts/stage-qml.py "$scanner" "$(qmake -query QT_INSTALL_QML)" "$imports"
    "$QT_ROOT/bin/macdeployqt" "$app" -qmldir="$root/src/qtui/qml" -qmlimport="$imports" \
        -no-codesign -no-strip 2>&1 | tee "$build/macdeployqt.log"
    # Some missing frameworks are logged without a failing exit code.
    if grep -q '^ERROR:' "$build/macdeployqt.log"; then exit 1; fi
    # Homebrew's default import location is share/qt/qml. macdeployqt
    # stages modules directly under the bundle's Resources/qml instead.
    printf '[Paths]\nPlugins = ../PlugIns\nQmlImports = qml\nTranslations = translations\n' > "$resources/qt.conf"
    ditto third_party/qt "$resources/licenses/qt"
    cp LICENSE "$resources/licenses/"
    for dep in "$loader" "$molten"; do
        mkdir -p "$resources/licenses/$(basename "$dep")"
        cp "$dep"/LICENSE* "$resources/licenses/$(basename "$dep")/"
    done
    cp README.md assets/data_hp.grf "$stage/"
}

verify() {
    test "$(plutil -extract CFBundleIconFile raw "$contents/Info.plist")" = OpenMidgard.icns
    test -s "$resources/OpenMidgard.icns"
    test -f "$contents/PlugIns/platforms/libqcocoa.dylib"
    test -f "$frameworks/QtSvg.framework/Versions/A/QtSvg"
    test -f "$contents/PlugIns/imageformats/libqsvg.dylib"
    test -f "$resources/qml/QtQuick/Shapes/qmldir"
    test ! -d "$resources/qml/QtQuick/Controls"

    # The runner has Homebrew and Qt installed. Reject accidental dependencies
    # on either even if a launch on that machine would succeed.
    while IFS= read -r -d '' bin; do
        if file -b "$bin" | grep -q 'Mach-O'; then
            lipo "$bin" -verify_arch arm64
            otool -arch arm64 -L "$bin" | awk 'NR > 1 && $1 !~ /^(@|\/System\/|\/usr\/lib\/)/ {print; bad=1} END {exit bad}'
        fi
    done < <(find "$contents" -type f \( -perm -100 -o -name '*.dylib' -o -name '*.so' \) -print0)
    codesign --force --sign - "$frameworks/libvulkan.1.dylib" "$frameworks/libMoltenVK.dylib"
    codesign --force --deep --sign - "$app"
    codesign --verify --deep --strict "$app"
}

smoke() {
    (cd "$stage" && QML_IMPORT_TRACE=1 "$exe" --check-macos-bundle) > "$build/bundle-check.log" 2>&1 || {
        tail -80 "$build/bundle-check.log"
        exit 1
    }
}

image() {
    cmp "$root/assets/data_hp.grf" "$stage/data_hp.grf"
    hdiutil create -quiet -ov -format UDZO -fs HFS+ -volname 'Open Midgard Experimental' -srcfolder "$stage" "$out/$asset"
    cd "$out"
    hdiutil verify "$asset"
    shasum -a 256 "$asset" > "$asset.sha256"
    shasum -a 256 -c "$asset.sha256"
}

case "${1:-all}" in
    deploy|verify|smoke|image) "$1" ;;
    all) deploy; verify; smoke; image ;;
    *) exit 2 ;;
esac
