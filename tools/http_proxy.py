#!/usr/bin/env python3
"""Tiny HTTP/HTTPS forward proxy (plain GET/POST + CONNECT) so the tablet can reach the
internet through the Mac over USB networking without NAT/sudo.

On the tablet: http_proxy=https_proxy=http://192.168.7.1:3128 (apt: /etc/apt/apt.conf.d/01proxy)

usage: http_proxy.py [--host 192.168.7.1] [--port 3128]
Only clients from --allow (default 192.168.7.0/24) are served.
"""
import argparse, ipaddress, select, socket, threading, time
from urllib.parse import urlsplit


def log(*a):
    print(time.strftime('%H:%M:%S'), *a, flush=True)


def pipe(a, b):
    socks = [a, b]
    try:
        while True:
            r, _, x = select.select(socks, [], socks, 300)
            if x or not r:
                return
            for s in r:
                data = s.recv(65536)
                if not data:
                    return
                (b if s is a else a).sendall(data)
    except OSError:
        return


def read_head(c):
    buf = b''
    while b'\r\n\r\n' not in buf:
        chunk = c.recv(65536)
        if not chunk:
            return None, b''
        buf += chunk
        if len(buf) > 1 << 20:
            return None, b''
    head, rest = buf.split(b'\r\n\r\n', 1)
    return head.decode('latin-1'), rest


def handle(c, addr):
    try:
        head, rest = read_head(c)
        if not head:
            return
        lines = head.split('\r\n')
        method, target, ver = lines[0].split(' ', 2)
        if method == 'CONNECT':
            host, _, port = target.rpartition(':')
            u = socket.create_connection((host.strip('[]'), int(port)), timeout=30)
            c.sendall(b'HTTP/1.1 200 Connection established\r\n\r\n')
            if rest:
                u.sendall(rest)
        elif target == '/epoch':
            # direct (non-proxy) request: the tablet has no RTC driver, it sets its clock from this
            body = str(int(time.time())).encode()
            c.sendall(b'HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\nContent-Length: %d\r\n\r\n' % len(body) + body)
            log(addr[0], 'epoch')
            return
        else:
            p = urlsplit(target)
            if p.scheme != 'http' or not p.hostname:
                c.sendall(b'HTTP/1.1 400 Bad Request\r\nConnection: close\r\n\r\n')
                return
            u = socket.create_connection((p.hostname, p.port or 80), timeout=30)
            path = (p.path or '/') + ('?' + p.query if p.query else '')
            hdrs = [l for l in lines[1:] if not l.lower().startswith(('proxy-connection:', 'proxy-authorization:'))]
            u.sendall(f'{method} {path} {ver}\r\n'.encode('latin-1') +
                      '\r\n'.join(hdrs).encode('latin-1') + b'\r\n\r\n' + rest)
        u.settimeout(None)
        c.settimeout(None)
        log(addr[0], method, target[:100])
        pipe(c, u)
        u.close()
    except Exception as e:  # noqa: BLE001 - keep the proxy alive on any per-connection error
        log(addr[0], 'error', e)
        try:
            c.sendall(b'HTTP/1.1 502 Bad Gateway\r\nConnection: close\r\n\r\n')
        except OSError:
            pass
    finally:
        c.close()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--host', default='0.0.0.0')
    ap.add_argument('--port', type=int, default=3128)
    ap.add_argument('--allow', default='192.168.7.0/24')
    a = ap.parse_args()
    allow = ipaddress.ip_network(a.allow)
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind((a.host, a.port))
    s.listen(64)
    log(f'proxy on {a.host}:{a.port}, allowing {allow}')
    while True:
        c, addr = s.accept()
        if ipaddress.ip_address(addr[0]) not in allow:
            c.close()
            continue
        threading.Thread(target=handle, args=(c, addr), daemon=True).start()


if __name__ == '__main__':
    main()
