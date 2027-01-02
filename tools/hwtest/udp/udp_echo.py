#!/usr/bin/env python3
"""The computer's side of the UDP probe (source/main.cpp): sends packets back,
streams them when asked, counts those that come. Stop it with Ctrl+C.

    python3 tools/hwtest/udp/udp_echo.py [--port 27099]

Answers only to addresses of a private network: a packet with a false sender
could otherwise have it stream at somebody else.
"""
import argparse
import ipaddress
import socket
import struct
import threading
import time

MAGIC = 0x31505548
HEAD = struct.Struct('<IIIIHHII')
HELLO, HELLO_BACK, ECHO, ASK_DOWN, DOWN, UP, ASK_UP, UP_SAYS = range(1, 9)
MOST_RATE, MOST_COUNT, MOST_SIZE = 300, 2048, 4096


def stream(sock, who, run, size, rate, count):
    fill = bytes(size - HEAD.size)
    begin = time.monotonic()
    for seq in range(count):
        wait = begin + seq / rate - time.monotonic()
        if wait > 0:
            time.sleep(wait)
        sock.sendto(HEAD.pack(MAGIC, run, seq, 0, DOWN, size, 0, 0) + fill, who)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--port', type=int, default=27099)
    args = ap.parse_args()
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(('', args.port))
    print(f'Waiting for the console on UDP port {args.port}.', flush=True)
    asked = {}  # who -> the last run streamed to it
    ups = {}  # who -> [run, count, first, last]
    while True:
        data, who = sock.recvfrom(65535)
        if len(data) < HEAD.size or not ipaddress.ip_address(who[0]).is_private:
            continue
        magic, run, seq, _, kind, size, a, b = HEAD.unpack_from(data)
        if magic != MAGIC:
            continue
        if kind == ECHO:
            sock.sendto(data, who)
        elif kind == HELLO:
            print('A console has come.', flush=True)
            sock.sendto(HEAD.pack(MAGIC, run, seq, 0, HELLO_BACK, HEAD.size, 0, 0), who)
        elif kind == ASK_DOWN:
            if asked.get(who) == run or not (HEAD.size <= size <= MOST_SIZE and 0 < a <= MOST_RATE and 0 < b <= MOST_COUNT):
                continue
            asked[who] = run
            print(f'  sending {b} of {size} bytes, {a} a second', flush=True)
            threading.Thread(target=stream, args=(sock, who, run, size, a, b), daemon=True).start()
        elif kind == UP:
            now = time.monotonic()
            if who not in ups or ups[who][0] != run:
                ups[who] = [run, 0, now, now]
            ups[who][1] += 1
            ups[who][3] = now
        elif kind == ASK_UP:
            _, count, first, last = ups[who] if who in ups and ups[who][0] == run else (run, 0, 0, 0)
            sock.sendto(HEAD.pack(MAGIC, run, seq, 0, UP_SAYS, HEAD.size, count, int((last - first) * 1000)), who)


if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        pass
