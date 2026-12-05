#!/bin/bash
# Removes MAX Tracker (VST3, Audio Unit and app).
echo "Removing MAX Tracker (your password may be asked for)..."
sudo rm -rf "/Library/Audio/Plug-Ins/VST3/MAX Tracker.vst3" "/Library/Audio/Plug-Ins/Components/MAX Tracker.component" "/Applications/MAX Tracker.app"
rm -rf "$HOME/Library/Audio/Plug-Ins/VST3/MAX Tracker.vst3" "$HOME/Library/Audio/Plug-Ins/Components/MAX Tracker.component"
for id in vst3 au app; do sudo pkgutil --forget "com.maxaudio.maxtracker.$id" >/dev/null 2>&1; done
killall -9 AudioComponentRegistrar >/dev/null 2>&1
echo "Done."
