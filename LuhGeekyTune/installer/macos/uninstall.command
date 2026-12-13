#!/bin/bash
# Removes Luh Geeky Tune from this Mac: the VST3 and Audio Unit plug-ins, the standalone
# app, this folder's files and the installer receipts. Saved presets in
# ~/Documents/LuhGeekyTune are kept. Pass --yes to skip the confirmation.
set -u
NAME="Luh Geeky Tune"
ID="audio.nightcircuit.luhgeekytune"
SUPPORT="/Library/Application Support/LuhGeekyTune"
BUNDLES=("/Library/Audio/Plug-Ins/VST3/$NAME.vst3"
         "/Library/Audio/Plug-Ins/Components/$NAME.component"
         "/Applications/$NAME.app")
FILES=("$SUPPORT/Quick-Start.txt" "$SUPPORT/COPYING.txt" "$SUPPORT/LuhGeekyTune-Source.zip"
       "$SUPPORT/Uninstall $NAME.command")

ours() { # Only remove bundles that carry this product's identifier.
    [ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$1/Contents/Info.plist" 2>/dev/null)" = "$ID" ]
}

if [ "$(id -u)" -ne 0 ]; then
    echo "This removes $NAME from this Mac:"
    for b in "${BUNDLES[@]}"; do [ -e "$b" ] && echo "  $b"; done
    echo "  $SUPPORT (guide, license, source, this uninstaller)"
    echo "Saved presets in ~/Documents/LuhGeekyTune are kept. Quit your DAW first."
    if [ "${1:-}" != "--yes" ]; then
        read -r -p "Remove $NAME? [y/N] " answer
        case "$answer" in [yY]*) ;; *) echo "Nothing was removed."; exit 1 ;; esac
    fi
    echo "Your Mac password is needed to remove files from /Library and Applications."
    exec /usr/bin/sudo /bin/bash "$0" --yes
fi

failed=0
for b in "${BUNDLES[@]}"; do
    [ -e "$b" ] || continue
    if ours "$b"; then
        /bin/rm -rf "$b" && echo "Removed $b" || { echo "Could not remove $b"; failed=1; }
    else
        echo "Left $b in place: it is not this product's bundle."
    fi
done
for f in "${FILES[@]}"; do
    [ -e "$f" ] && { /bin/rm -f "$f" && echo "Removed $f" || { echo "Could not remove $f"; failed=1; }; }
done
/bin/rmdir "$SUPPORT" 2>/dev/null
for part in vst3 au app support; do
    /usr/sbin/pkgutil --forget "$ID.$part" >/dev/null 2>&1
done
# Let Audio Unit hosts see the change without logging out.
/usr/bin/killall -9 AudioComponentRegistrar >/dev/null 2>&1
if [ $failed -eq 0 ]; then
    echo "$NAME has been removed. Restart any DAW that was open."
else
    echo "Some files could not be removed. Quit your DAW and run this again."
fi
exit $failed
