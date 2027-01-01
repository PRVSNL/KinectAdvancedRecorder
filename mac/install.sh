#!/bin/bash
# Builds Kinect Advanced Recorder and puts it in your Applications folder. It is safe to run again.
set -eE
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="$HOME/.kinect-recorder-build"
DRIVER="$WORK/driver"
APP="$HOME/Applications/Kinect Advanced Recorder.app"
# This version of the open source Kinect v2 driver is known to run on Apple Silicon.
DRIVER_VERSION=fd64c5d9b214df6f6a55b4419357e51083f15d93

stop() {
    echo
    echo "STOPPED: $1"
    exit 1
}
# Long build output goes to a file, and only its end is shown when something goes wrong.
quietly() {
    "$@" >"$WORK/build.log" 2>&1 || {
        tail -30 "$WORK/build.log"
        return 1
    }
}
trap 'echo; echo "STOPPED: that step failed. The last lines above say why."' ERR

[ "$(uname -s)" = Darwin ] || stop "This installer is for a Mac."
# A Terminal running under Rosetta would build for Intel, and the Kinect's USB stream fails there.
if [ "$(sysctl -in hw.optional.arm64)" = 1 ] && [ "$(uname -m)" != arm64 ]; then
    exec arch -arm64 /bin/bash "$HERE/install.sh"
fi

BREW=""
for b in /opt/homebrew/bin/brew /usr/local/bin/brew; do
    if [ -x "$b" ]; then
        BREW="$b"
        break
    fi
done
if [ -z "$BREW" ]; then
    echo "Homebrew is needed first. Paste this line into Terminal, follow its steps, then run this installer again:"
    echo
    echo '  /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"'
    trap - ERR
    exit 1
fi
PREFIX="$("$BREW" --prefix)"
export PATH="$PREFIX/bin:$PATH"

echo "1/4  Installing the tools it needs"
for p in cmake pkgconf libusb glfw jpeg-turbo ffmpeg; do
    "$BREW" list --versions "$p" >/dev/null 2>&1 || "$BREW" install "$p"
done

# NDI belongs to another company, so it is only installed when you ask for it.
if [ ! -e /usr/local/lib/libndi.dylib ] && ! ls "/Applications/NDI Video Monitor.app" >/dev/null 2>&1; then
    printf "Install NDI too, to send the view over your network? It asks for your Mac password. [y/N] "
    read -r answer || answer=""
    case "$answer" in
    [yY]*) "$BREW" install --cask libndi || echo "NDI did not install. Everything else works without it." ;;
    esac
fi

echo "2/4  Building the Kinect driver"
mkdir -p "$WORK"
if [ ! -f "$DRIVER/.done-$DRIVER_VERSION" ]; then
    SOURCE="$WORK/libfreenect2"
    [ -d "$SOURCE/.git" ] || git clone https://github.com/OpenKinect/libfreenect2.git "$SOURCE"
    git -C "$SOURCE" checkout -q "$DRIVER_VERSION"
    # VideoToolbox is off because its color decoder is reported to crash on Apple Silicon.
    TurboJPEG_ROOT="$PREFIX/opt/jpeg-turbo" quietly cmake -S "$SOURCE" -B "$WORK/driver-build" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$DRIVER" -DCMAKE_PREFIX_PATH="$PREFIX" \
        -DCMAKE_INSTALL_NAME_DIR="$DRIVER/lib" -DCMAKE_INSTALL_RPATH="$PREFIX/lib" \
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DVIDEOTOOLBOX_LIBRARY=OFF -DENABLE_OPENCL=ON -DENABLE_OPENGL=OFF \
        -DENABLE_CUDA=OFF -DBUILD_EXAMPLES=OFF -DBUILD_OPENNI2_DRIVER=OFF -Wno-dev
    quietly cmake --build "$WORK/driver-build" -j "$(sysctl -n hw.ncpu)"
    quietly cmake --install "$WORK/driver-build"
    touch "$DRIVER/.done-$DRIVER_VERSION"
fi

echo "3/4  Building Kinect Advanced Recorder"
rm -rf "$WORK/full-app-build" # the last build may have come from another folder
quietly cmake -S "$HERE" -B "$WORK/full-app-build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PREFIX" \
    -DFREENECT2_DIR="$DRIVER" -Wno-dev
quietly cmake --build "$WORK/full-app-build" -j "$(sysctl -n hw.ncpu)"

echo "4/4  Putting it in Applications"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$WORK/full-app-build/KinectAdvancedRecorder" "$APP/Contents/MacOS/KinectAdvancedRecorder"
cat > "$APP/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleExecutable</key><string>KinectAdvancedRecorder</string>
    <key>CFBundleIdentifier</key><string>com.prvsnl.kinectadvancedrecorder</string>
    <key>CFBundleName</key><string>Kinect Advanced Recorder</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>1.0.1</string>
    <key>CFBundleVersion</key><string>1</string>
    <key>CFBundleIconFile</key><string>icon</string>
    <key>NSHighResolutionCapable</key><true/>
    <key>NSAppSleepDisabled</key><true/>
    <key>NSMicrophoneUsageDescription</key><string>Records sound with your videos, if you turn that on.</string>
    <key>NSLocalNetworkUsageDescription</key><string>Sends the view to NDI viewers on your network.</string>
    <key>NSBonjourServices</key><array><string>_ndi._tcp</string></array>
</dict>
</plist>
PLIST
# The icon is only decoration, so nothing stops when it cannot be made.
(
    set="$WORK/icon.iconset"
    icon="$HERE/icon.png"
    [ -f "$icon" ] || icon="$HERE/../docs/icon.png"
    mkdir -p "$set"
    for s in 16 32 128 256 512; do
        sips -z $s $s "$icon" --out "$set/icon_${s}x$s.png"
        sips -z $((s * 2)) $((s * 2)) "$icon" --out "$set/icon_${s}x$s@2x.png"
    done
    iconutil -c icns "$set" -o "$APP/Contents/Resources/icon.icns"
) >/dev/null 2>&1 || true
codesign --force --sign - "$APP"

trap - ERR
echo
echo "Done. Kinect Advanced Recorder is in the Applications folder inside your home folder."
open "$APP"
