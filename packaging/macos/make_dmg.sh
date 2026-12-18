#!/bin/bash
# Packs the built plugin into dist/MAX-Tracker-<version>-macOS.dmg: a double-click installer (.pkg) that puts
#   MAX Tracker.vst3       in /Library/Audio/Plug-Ins/VST3        (Reaper, Live, Bitwig, Cubase, Studio One...)
#   MAX Tracker.component  in /Library/Audio/Plug-Ins/Components  (Logic, GarageBand; Reaper can use it too)
#   MAX Tracker.app        in /Applications                       (the tracker on its own, no DAW needed)
# plus a read-me and an uninstaller.        packaging/macos/make_dmg.sh [version]   (from the repository root)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"
VERSION="${1:-}"
# not a version (a branch name, or nothing): the one in CMakeLists.txt
[[ "$VERSION" =~ ^[0-9]+(\.[0-9]+)*$ ]] || VERSION="$(sed -nE 's/^project\(MaxTrackerVST VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)"  # a PR build passes "<n>/merge"
ART="build/MAXTracker_artefacts/Release"
VST3="$ART/VST3/MAX Tracker.vst3"
AU="$ART/AU/MAX Tracker.component"
APP="$ART/Standalone/MAX Tracker.app"
[ -d "$VST3" ] || { echo "no VST3 built at $VST3"; exit 1; }

WORK="$(mktemp -d)"
mkdir -p "$WORK/vst3/Library/Audio/Plug-Ins/VST3" "$WORK/au/Library/Audio/Plug-Ins/Components" "$WORK/app/Applications" \
  "$WORK/scripts" "$WORK/pkgs" "$WORK/dmg" dist

sign() { codesign --force --deep --timestamp=none -s - "$1"; }  # ad-hoc: Apple Silicon refuses unsigned code
cp -R "$VST3" "$WORK/vst3/Library/Audio/Plug-Ins/VST3/" && sign "$WORK/vst3/Library/Audio/Plug-Ins/VST3/MAX Tracker.vst3"
HAVE_AU=0; HAVE_APP=0
if [ -d "$AU" ]; then cp -R "$AU" "$WORK/au/Library/Audio/Plug-Ins/Components/" && sign "$WORK/au/Library/Audio/Plug-Ins/Components/MAX Tracker.component"; HAVE_AU=1; fi
if [ -d "$APP" ]; then cp -R "$APP" "$WORK/app/Applications/" && sign "$WORK/app/Applications/MAX Tracker.app"; HAVE_APP=1; fi

cat > "$WORK/scripts/postinstall" <<'POST'
#!/bin/bash
# make Logic / GarageBand pick up the new Audio Unit
killall -9 AudioComponentRegistrar >/dev/null 2>&1 || true
exit 0
POST
chmod +x "$WORK/scripts/postinstall"

pkgbuild --root "$WORK/vst3" --identifier com.maxaudio.maxtracker.vst3 --version "$VERSION" --install-location / "$WORK/pkgs/vst3.pkg"
CHOICES='<line choice="vst3"/>'
DEFS='<choice id="vst3" title="VST3 plugin" description="For Reaper, Ableton Live, Bitwig, Cubase, Studio One..."><pkg-ref id="com.maxaudio.maxtracker.vst3"/></choice>
  <pkg-ref id="com.maxaudio.maxtracker.vst3">vst3.pkg</pkg-ref>'
if [ $HAVE_AU = 1 ]; then
  pkgbuild --root "$WORK/au" --identifier com.maxaudio.maxtracker.au --version "$VERSION" --install-location / --scripts "$WORK/scripts" "$WORK/pkgs/au.pkg"
  CHOICES="$CHOICES<line choice=\"au\"/>"
  DEFS="$DEFS
  <choice id=\"au\" title=\"Audio Unit\" description=\"For Logic Pro, GarageBand and MainStage.\"><pkg-ref id=\"com.maxaudio.maxtracker.au\"/></choice>
  <pkg-ref id=\"com.maxaudio.maxtracker.au\">au.pkg</pkg-ref>"
fi
if [ $HAVE_APP = 1 ]; then
  pkgbuild --root "$WORK/app" --identifier com.maxaudio.maxtracker.app --version "$VERSION" --install-location / "$WORK/pkgs/app.pkg"
  CHOICES="$CHOICES<line choice=\"app\"/>"
  DEFS="$DEFS
  <choice id=\"app\" title=\"MAX Tracker app\" description=\"The tracker on its own, without a DAW (in Applications).\"><pkg-ref id=\"com.maxaudio.maxtracker.app\"/></choice>
  <pkg-ref id=\"com.maxaudio.maxtracker.app\">app.pkg</pkg-ref>"
fi

cat > "$WORK/distribution.xml" <<DIST
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
  <title>MAX Tracker $VERSION</title>
  <os-version min="11.0"/>
  <options customize="allow" require-scripts="false" hostArchitectures="x86_64,arm64"/>
  <domains enable_localSystem="true"/>
  <choices-outline>$CHOICES</choices-outline>
  $DEFS
</installer-gui-script>
DIST
productbuild --distribution "$WORK/distribution.xml" --package-path "$WORK/pkgs" "$WORK/dmg/Install MAX Tracker.pkg"

cp packaging/macos/READ_ME_FIRST.txt "$WORK/dmg/READ ME FIRST.txt"
cp packaging/macos/uninstall.command "$WORK/dmg/Uninstall MAX Tracker.command"
chmod +x "$WORK/dmg/Uninstall MAX Tracker.command"
OUT="dist/MAX-Tracker-$VERSION-macOS.dmg"
rm -f "$OUT"
hdiutil create -volname "MAX Tracker $VERSION" -srcfolder "$WORK/dmg" -fs HFS+ -format UDZO -ov "$OUT"
echo "Made $OUT"
