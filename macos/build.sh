#!/usr/bin/env bash
set -euo pipefail

# Builds a universal (arm64 + x86_64) macOS 13+ app bundle using only Xcode command line tools.
# Usage: bash macos/build.sh

MACOS_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_ROOT="$(cd "$MACOS_DIR/.." && pwd)"
BUILD_DIR="$MACOS_DIR/build"
DIST_DIR="$MACOS_DIR/dist"
APP="$DIST_DIR/ShunluRecorder.app"

rm -rf "$BUILD_DIR" "$APP"
mkdir -p "$BUILD_DIR" "$APP/Contents/MacOS" "$APP/Contents/Resources"

SDK_PATH="$(xcrun --sdk macosx --show-sdk-path)"
SWIFT_FLAGS=(
    -O -whole-module-optimization -parse-as-library -swift-version 5
    -sdk "$SDK_PATH"
    -framework SwiftUI -framework AppKit -framework ScreenCaptureKit
    -framework AVFoundation -framework CoreMedia -framework CoreVideo
    -framework CoreGraphics -framework Carbon -framework AudioToolbox
    -framework UniformTypeIdentifiers
)
SOURCES=("$MACOS_DIR"/Sources/*.swift)

echo "[1/4] Compiling Swift sources (arm64 + x86_64) ..."
xcrun swiftc "${SWIFT_FLAGS[@]}" -target arm64-apple-macos13.0 "${SOURCES[@]}" -o "$BUILD_DIR/ShunluRecorder-arm64"
xcrun swiftc "${SWIFT_FLAGS[@]}" -target x86_64-apple-macos13.0 "${SOURCES[@]}" -o "$BUILD_DIR/ShunluRecorder-x86_64"
xcrun lipo -create "$BUILD_DIR/ShunluRecorder-arm64" "$BUILD_DIR/ShunluRecorder-x86_64" -output "$BUILD_DIR/ShunluRecorder"

echo "[2/4] Assembling ShunluRecorder.app ..."
cp "$BUILD_DIR/ShunluRecorder" "$APP/Contents/MacOS/ShunluRecorder"
chmod +x "$APP/Contents/MacOS/ShunluRecorder"
cp "$MACOS_DIR/Info.plist" "$APP/Contents/Info.plist"

ICONSET="$BUILD_DIR/AppIcon.iconset"
mkdir -p "$ICONSET"
SRC_ICON="$PROJECT_ROOT/assets/logo_1024.png"
if [[ ! -f "$SRC_ICON" ]]; then
    SRC_ICON="$PROJECT_ROOT/assets/logo_256.png"
fi
for size in 16 32 128 256 512; do
    sips -z "$size" "$size" "$SRC_ICON" --out "$ICONSET/icon_${size}x${size}.png" >/dev/null
    sips -z "$((size * 2))" "$((size * 2))" "$SRC_ICON" --out "$ICONSET/icon_${size}x${size}@2x.png" >/dev/null
done
iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/AppIcon.icns"

for doc in README.md LICENSE QUICKSTART.txt; do
    if [[ -f "$PROJECT_ROOT/$doc" ]]; then
        cp "$PROJECT_ROOT/$doc" "$APP/Contents/Resources/$doc"
    fi
done

echo "[3/4] Ad-hoc code signing ..."
codesign --force --deep --sign - "$APP" >/dev/null
codesign --verify --deep --strict "$APP"

echo "[4/4] Packaging zip ..."
ZIP="$DIST_DIR/ShunluRecorder-macOS-universal.zip"
rm -f "$ZIP"
ditto -c -k --sequesterRsrc --keepParent "$APP" "$ZIP"

echo "Built:    $APP"
echo "Packaged: $ZIP"
lipo -info "$APP/Contents/MacOS/ShunluRecorder"
