#!/usr/bin/env python3
"""Minimal DHCP server for a direct cable to the Wandboard: bound to one interface (IP_BOUND_IF), answers only
MACs starting 00:1f:7b (Technexion). Usage: minidhcp.py IFACE SERVER_IP OFFER_IP NETMASK"""
import socket, struct, sys, time

iface, server_ip, offer_ip, mask = sys.argv[1:5]
IP_BOUND_IF = 25
idx = socket.if_nametoindex(iface)
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
s.setsockopt(socket.IPPROTO_IP, IP_BOUND_IF, idx)
s.bind(("0.0.0.0", 67))
print(f"listening on {iface} (index {idx}), offering {offer_ip}", flush=True)


def opt(code, data):
    return bytes([code, len(data)]) + data


while True:
    pkt, addr = s.recvfrom(2048)
    if len(pkt) < 240 or pkt[0] != 1:
        continue
    mac = pkt[28:34]
    if mac[:3] != b"\x00\x1f\x7b":
        print("ignored", mac.hex(":"), flush=True)
        continue
    xid = pkt[4:8]
    opts, i, mtype = pkt[240:], 0, None
    while i < len(opts) and opts[i] != 255:
        if opts[i] == 0:
            i += 1
            continue
        c, l = opts[i], opts[i + 1]
        if c == 53:
            mtype = opts[i + 2]
        i += 2 + l
    if mtype not in (1, 3):
        continue
    reply_type = 2 if mtype == 1 else 5
    hdr = struct.pack("!BBBB4sHH4s4s4s4s16s64s128s", 2, 1, 6, 0, xid, 0, 0x8000, b"\0" * 4,
                      socket.inet_aton(offer_ip), socket.inet_aton(server_ip), b"\0" * 4,
                      mac + b"\0" * 10, b"\0" * 64, b"\0" * 128)
    o = b"\x63\x82\x53\x63" + opt(53, bytes([reply_type])) + opt(54, socket.inet_aton(server_ip)) + \
        opt(51, struct.pack("!I", 86400)) + opt(1, socket.inet_aton(mask)) + b"\xff"
    s.sendto(hdr + o, ("255.255.255.255", 68))
    print(time.strftime("%H:%M:%S"), {1: "DISCOVER->OFFER", 3: "REQUEST->ACK"}[mtype], mac.hex(":"), offer_ip,
          flush=True)
