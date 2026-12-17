#!/bin/bash
# Build just the UIKit components and exercise them on a booted iOS Simulator.
set -euo pipefail
cd "$(dirname "$0")/.."

sim="${SIMULATOR_ID:-booted}"
app="$PWD/build/ui/AppearanceTests.app"
mkdir -p "$app"
cp tests/ui/Info.plist "$app/"
bundle=$(plutil -extract CFBundleIdentifier raw "$app/Info.plist")
xcrun --sdk iphonesimulator clang \
    -isysroot "$(xcrun --sdk iphonesimulator --show-sdk-path)" \
    -target "$(uname -m)-apple-ios15.0-simulator" -fobjc-arc -Wall \
    -IGUI/Appearance -IGUI/Components -IGUI/Support \
    -framework UIKit -framework Foundation -framework QuartzCore -framework CoreGraphics \
    GUI/Appearance/*.m GUI/Components/SY{PanelHeader,PanelTabBar,ResultCell,Toast}.m \
    tests/ui/main.m -o "$app/AppearanceTests"

xcrun simctl install "$sim" "$app"
if [[ "${1:-}" == "--preview" ]]; then
    exec xcrun simctl launch --terminate-running-process "$sim" "$bundle" --preview
fi

# simctl launch reports launch success even when the app subsequently crashes.
# Require an explicit test result from this run, with a bounded wait.
report="report-$(uuidgen).txt"
data=$(xcrun simctl get_app_container "$sim" "$bundle" data)
xcrun simctl launch --terminate-running-process "$sim" "$bundle" "$report"
for ((i=0; i<150; i++)); do
    if [[ -f "$data/tmp/$report" ]]; then
        cat "$data/tmp/$report"
        grep -q '^PASS ' "$data/tmp/$report"
        exit
    fi
    sleep 0.2
done
echo "Timed out waiting for the UIKit tests. Check Simulator logs." >&2
exit 1
