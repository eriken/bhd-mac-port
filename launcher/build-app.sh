#!/bin/zsh
# Build "BHD Mac Port Launcher.app" into launcher/build/. Needs only the
# Xcode Command Line Tools. The app remembers this project folder, so rebuild
# it if the folder moves. With --bundle it records no folder: package.py then
# fills Contents/Resources with the toolkit and the game config.
set -e
BUNDLE=0; [[ "$1" == "--bundle" ]] && BUNDLE=1
HERE=${0:A:h}
ROOT=${HERE:h}
# The downloadable app is "BHD Mac Port" (it holds the game once built); the
# checkout's own launcher keeps "Launcher" in its name to tell them apart.
NAME="BHD Mac Port"; ((BUNDLE)) || NAME="BHD Mac Port Launcher"
ID=dev.recompkit.dfbhd.launcher; ((BUNDLE)) || ID=dev.recompkit.dfbhd.launcher-dev
OUT=${DFBHD_PACKAGE_OUT:-$HERE/build}
APP="$OUT/$NAME.app"
# DFBHD_VERSION sets the version the app shows (the release workflow passes the tag).
VERSION=${DFBHD_VERSION:-1.0}
cd "$HERE"
swift build -c release
BIN=$(swift build -c release --show-bin-path)/DFBHDLauncher
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$BIN" "$APP/Contents/MacOS/DFBHDLauncher"

# App icon: the launcher draws its own logo at 1024 px; iconutil makes the sizes.
ICONSET="$OUT/AppIcon.iconset"
rm -rf "$ICONSET"; mkdir -p "$ICONSET"
"$BIN" --icon "$ICONSET/icon_512x512@2x.png"
for s in 16 32 128 256 512; do
  sips -z $s $s "$ICONSET/icon_512x512@2x.png" --out "$ICONSET/icon_${s}x${s}.png" >/dev/null
  d=$((s * 2))
  [[ $s == 512 ]] || sips -z $d $d "$ICONSET/icon_512x512@2x.png" --out "$ICONSET/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/AppIcon.icns"
rm -rf "$ICONSET"

cat > "$APP/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleExecutable</key><string>DFBHDLauncher</string>
  <key>CFBundleIdentifier</key><string>$ID</string>
  <key>CFBundleName</key><string>$NAME</string>
  <key>CFBundleDisplayName</key><string>$NAME</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$VERSION</string>
  <key>CFBundleVersion</key><string>1</string>
  <key>CFBundleIconFile</key><string>AppIcon</string>
  <key>LSMinimumSystemVersion</key><string>14.0</string>
  <key>NSHighResolutionCapable</key><true/>
$( ((BUNDLE)) || echo "  <key>DFBHDProjectRoot</key><string>$ROOT</string>")
</dict>
</plist>
PLIST
codesign --force --sign - "$APP" >/dev/null
echo "built $APP"
