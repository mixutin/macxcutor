#!/bin/bash
# Strip hardened runtime, add entitlements, ad-hoc re-sign the Roblox app.
# Requires sudo.
set -e

APP="/Applications/Roblox.app"
PLAYER="$APP/Contents/MacOS/RobloxPlayer"
ENT="/tmp/macxcutor-ent.plist"

if [ ! -d "$APP" ]; then
    echo "Roblox.app not at $APP"
    exit 1
fi

if [ ! -f "$PLAYER.orig" ]; then
    echo "[+] backing up original RobloxPlayer"
    sudo cp "$PLAYER" "$PLAYER.orig"
fi

echo "[+] stripping quarantine"
sudo xattr -dr com.apple.quarantine "$APP" 2>/dev/null || true

cat > "$ENT" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>com.apple.security.get-task-allow</key><true/>
  <key>com.apple.security.cs.disable-library-validation</key><true/>
  <key>com.apple.security.cs.allow-dyld-environment-variables</key><true/>
  <key>com.apple.security.cs.allow-unsigned-executable-memory</key><true/>
  <key>com.apple.security.cs.allow-jit</key><true/>
  <key>com.apple.security.cs.disable-executable-page-protection</key><true/>
</dict></plist>
PLIST

echo "[+] stripping signature"
sudo codesign --remove-signature "$APP" || true
sudo codesign --remove-signature "$PLAYER" || true

echo "[+] ad-hoc resign (strips hardened runtime via --options=)"
sudo codesign --force --deep --sign - \
    --entitlements "$ENT" \
    --options= \
    "$APP"

echo "[+] verifying"
codesign -dv --entitlements - "$PLAYER" 2>&1 | head -30
echo "[+] done"
