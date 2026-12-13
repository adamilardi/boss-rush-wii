#!/usr/bin/env python3
"""Tiny command-line client for the Wii network agent (agent/main.c).

Usage:
  python3 agent/client.py [wii-ip]     # interactive, commands on stdin
  echo "LIST sd:/apps" | python3 agent/client.py 192.168.0.57

Commands are the agent's own (PING INFO LIST CAT STAT HASH FREE WRITE
MKDIR DEL REN QUIT HELP). Two local conveniences:
  CATB <remote>        download raw bytes to stdout buffer file cat.out
  WRITE <remote> @file upload a local file
Lines ending with "." terminate LIST/INFO replies.
"""
import socket, sys

HOST = sys.argv[1] if len(sys.argv) > 1 else "192.168.0.57"
PORT = 9777


class C:
    def __init__(self, s):
        self.s = s
        self.buf = b""

    def _fill(self):
        d = self.s.recv(65536)
        if not d:
            raise IOError("agent closed the connection")
        self.buf += d

    def line(self):
        while b"\n" not in self.buf:
            self._fill()
        ln, self.buf = self.buf.split(b"\n", 1)
        return ln.decode(errors="replace")

    def exact(self, n):
        while len(self.buf) < n:
            self._fill()
        out, self.buf = self.buf[:n], self.buf[n:]
        return out

    def cmd(self, t):
        self.s.sendall(t.encode() + b"\n")


def main():
    c = C(socket.create_connection((HOST, PORT), timeout=15))
    c.s.settimeout(60)
    for raw in sys.stdin:
        line = raw.strip()
        if not line:
            continue
        if line.startswith("CATB "):
            c.cmd("CAT " + line[5:])
            hdr = c.line()
            if hdr.startswith("OK"):
                data = c.exact(int(hdr.split()[1]))
                open("cat.out", "wb").write(data)
                print(f"[cat.out {len(data)} bytes]")
            else:
                print(hdr)
            continue
        if line.startswith("WRITE ") and " @" in line:
            remote, local = line[6:].split(" @", 1)
            data = open(local, "rb").read()
            c.cmd(f"WRITE {remote} {len(data)}")
            c.s.sendall(data)
            print(c.line())
            continue
        c.cmd(line)
        r = c.line()
        print(r)
        if r == "OK" and line.split()[0] in ("LIST", "INFO"):
            while True:
                r = c.line()
                print(r)
                if r == ".":
                    break
        elif line.startswith("CAT ") and r.startswith("OK"):
            data = c.exact(int(r.split()[1]))
            sys.stdout.write(data.decode(errors="replace"))
            if not data.endswith(b"\n"):
                print()
        if line == "QUIT":
            break
    c.s.close()


if __name__ == "__main__":
    main()
