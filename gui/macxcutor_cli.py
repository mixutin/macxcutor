#!/usr/bin/env python3
"""
macxcutor_cli.py — minimal GUI stand-in. Connects to the dylib's UDS and
sends a script file. For a real SwiftUI app see gui/ README.
"""
import socket, struct, os, sys

def send(script_path):
    home = os.path.expanduser("~")
    sock_path = f"{home}/Library/Application Support/macxcutor/exec.sock"
    with open(script_path, "rb") as f:
        src = f.read()
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect(sock_path)
    s.sendall(struct.pack("<I", len(src)))
    s.sendall(src)
    (ln,) = struct.unpack("<I", s.recv(4))
    print(s.recv(ln).decode("utf-8", "replace"))

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print("usage: macxcutor_cli.py <script.luau>"); sys.exit(1)
    send(sys.argv[1])
