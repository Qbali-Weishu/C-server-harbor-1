#!/usr/bin/env python3
"""kvcached 运维命令行客户端(排查用)。

用法:
    kvc-cli.py [--host HOST] [--port PORT] set <key> <ttl_sec> <value>
    kvc-cli.py [--host HOST] [--port PORT] get <key>
    kvc-cli.py [--host HOST] [--port PORT] del <key>
    kvc-cli.py [--host HOST] [--port PORT] expire <key> <ttl_sec>
    kvc-cli.py [--host HOST] [--port PORT] ttl <key>
    kvc-cli.py [--host HOST] [--port PORT] stats
    kvc-cli.py [--host HOST] [--port PORT] ping
"""

import argparse
import socket
import sys


class Client:
    def __init__(self, host, port, timeout=5.0):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.buf = b""

    def _read_line(self):
        while b"\r\n" not in self.buf:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise ConnectionError("connection closed by server")
            self.buf += chunk
        line, self.buf = self.buf.split(b"\r\n", 1)
        return line

    def _read_exact(self, n):
        while len(self.buf) < n:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise ConnectionError("connection closed by server")
            self.buf += chunk
        data, self.buf = self.buf[:n], self.buf[n:]
        return data

    def send(self, line, body=None):
        payload = line.encode() + b"\r\n"
        if body is not None:
            payload += body + b"\r\n"
        self.sock.sendall(payload)

    def get(self, key):
        self.send(f"GET {key}")
        head = self._read_line()
        if head == b"$-1":
            return None
        if not head.startswith(b"$"):
            raise ValueError(head.decode())
        n = int(head[1:])
        val = self._read_exact(n)
        self._read_exact(2)  # trailing \r\n
        return val

    def simple(self, line, body=None):
        self.send(line, body)
        return self._read_line().decode()

    def stats(self):
        self.send("STATS")
        out = {}
        while True:
            line = self._read_line().decode()
            if line == "END":
                return out
            name, _, value = line.partition(" ")
            out[name] = value


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=7601)
    ap.add_argument("cmd", nargs="+")
    args = ap.parse_args()

    cli = Client(args.host, args.port)
    cmd, rest = args.cmd[0].lower(), args.cmd[1:]

    if cmd == "set":
        key, ttl, value = rest[0], rest[1], " ".join(rest[2:]).encode()
        print(cli.simple(f"SET {key} {ttl} {len(value)}", value))
    elif cmd == "get":
        val = cli.get(rest[0])
        print("(nil)" if val is None else val.decode(errors="replace"))
    elif cmd == "del":
        print(cli.simple(f"DEL {rest[0]}"))
    elif cmd == "expire":
        print(cli.simple(f"EXPIRE {rest[0]} {rest[1]}"))
    elif cmd == "ttl":
        print(cli.simple(f"TTL {rest[0]}"))
    elif cmd == "stats":
        for k, v in cli.stats().items():
            print(f"{k} {v}")
    elif cmd == "ping":
        print(cli.simple("PING"))
    else:
        print(__doc__, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
