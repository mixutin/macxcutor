#!/bin/bash
set -e
cd "$(dirname "$0")"

echo "[+] building dylib"
make -C dylib

echo "[+] building loader"
make -C loader

echo "[+] copying offsets"
mkdir -p "$HOME/Library/Application Support/macxcutor"
cp offsets/0.750.0.7502041.json "$HOME/Library/Application Support/macxcutor/offsets.json"

echo "[+] done"
echo "    build/macxcutor.dylib"
echo "    build/macxcutor-inject"
echo ""
echo "Next:"
echo "    sudo scripts/sign-roblox.sh"
echo "    build/macxcutor-inject"
echo "    # then from another terminal:"
echo "    python3 gui/macxcutor_cli.py your-script.luau"
