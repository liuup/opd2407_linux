#!/usr/bin/env python3
"""Minimal NBD server (fixed-newstyle handshake) serving one image file read-write.

The OPD2407 initramfs connects with busybox `nbd-client 192.168.7.1 10809 /dev/nbd0`
and uses it as the Debian root filesystem.

usage: nbd_server.py IMAGE [--host 0.0.0.0] [--port 10809] [--ro]
"""
import argparse, ipaddress, os, socket, struct, subprocess, sys, threading, time

NBDMAGIC = b'NBDMAGIC'
IHAVEOPT = 0x49484156454F5054
REPLY_MAGIC = 0x3e889045565a9
REQ_MAGIC = 0x25609513
SIMPLE_REPLY_MAGIC = 0x67446698

FLAG_FIXED_NEWSTYLE, FLAG_NO_ZEROES = 1, 2
OPT_EXPORT_NAME, OPT_ABORT, OPT_LIST, OPT_INFO, OPT_GO = 1, 2, 3, 6, 7
REP_ACK, REP_SERVER, REP_INFO = 1, 2, 3
REP_ERR_UNSUP = (1 << 31) + 1
INFO_EXPORT = 0
T_HAS_FLAGS, T_READ_ONLY, T_SEND_FLUSH, T_SEND_FUA, T_SEND_TRIM = 1, 2, 4, 8, 32
CMD_READ, CMD_WRITE, CMD_DISC, CMD_FLUSH, CMD_TRIM = 0, 1, 2, 3, 4
CMD_FLAG_FUA = 1
EIO, EINVAL, EPERM = 5, 22, 1


def recvall(s, n):
    buf = bytearray()
    while len(buf) < n:
        chunk = s.recv(min(n - len(buf), 1 << 20))
        if not chunk:
            raise ConnectionError('peer closed')
        buf += chunk
    return bytes(buf)


def log(*a):
    print(time.strftime('%H:%M:%S'), *a, flush=True)


def configure_keepalive(conn):
    conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    conn.setsockopt(socket.SOL_SOCKET, socket.SO_KEEPALIVE, 1)
    # Detect dead tablet TCP sockets quickly (~19s) after an unclean reboot
    if hasattr(socket, 'TCP_KEEPALIVE'):  # macOS
        conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_KEEPALIVE, 10)
    elif hasattr(socket, 'TCP_KEEPIDLE'):  # Linux
        conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_KEEPIDLE, 10)
    if hasattr(socket, 'TCP_KEEPINTVL'):
        conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_KEEPINTVL, 3)
    if hasattr(socket, 'TCP_KEEPCNT'):
        conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_KEEPCNT, 3)


def serve(conn, addr, fd, size, ro):
    configure_keepalive(conn)
    tflags = T_HAS_FLAGS | T_SEND_FLUSH | T_SEND_FUA | T_SEND_TRIM | (T_READ_ONLY if ro else 0)
    conn.sendall(NBDMAGIC + struct.pack('>QH', IHAVEOPT, FLAG_FIXED_NEWSTYLE | FLAG_NO_ZEROES))
    cflags, = struct.unpack('>I', recvall(conn, 4))
    no_zeroes = bool(cflags & FLAG_NO_ZEROES)

    def opt_reply(opt, rtype, data=b''):
        conn.sendall(struct.pack('>QIII', REPLY_MAGIC, opt, rtype, len(data)) + data)

    # option haggling
    while True:
        magic, opt, ln = struct.unpack('>QII', recvall(conn, 16))
        data = recvall(conn, ln) if ln else b''
        if magic != IHAVEOPT:
            raise ConnectionError('bad option magic')
        if opt == OPT_EXPORT_NAME:
            conn.sendall(struct.pack('>QH', size, tflags) + (b'' if no_zeroes else b'\0' * 124))
            break
        if opt in (OPT_GO, OPT_INFO):
            opt_reply(opt, REP_INFO, struct.pack('>HQH', INFO_EXPORT, size, tflags))
            opt_reply(opt, REP_ACK)
            if opt == OPT_GO:
                break
            continue
        if opt == OPT_LIST:
            opt_reply(opt, REP_SERVER, struct.pack('>I', 0))
            opt_reply(opt, REP_ACK)
            continue
        if opt == OPT_ABORT:
            opt_reply(opt, REP_ACK)
            return
        opt_reply(opt, REP_ERR_UNSUP)

    log(f'{addr[0]} attached ({size >> 20} MiB, {"ro" if ro else "rw"})')
    nread = nwrite = 0
    last_fsync = time.monotonic()

    def maybe_fsync(force=False):
        nonlocal last_fsync
        now = time.monotonic()
        # Debounce APFS fsync on the 6+ GiB sparse image: Firefox SQLite / dpkg
        # burst hundreds of FUA/FLUSH requests that otherwise stall the single
        # NBD TCP loop until macOS USB-NCM hits ETIMEDOUT (Errno 60).
        if force or (now - last_fsync) >= 2.0:
            os.fsync(fd)
            last_fsync = time.monotonic()

    while True:
        magic, cflag, typ, handle, off, ln = struct.unpack('>IHHQQI', recvall(conn, 28))
        if magic != REQ_MAGIC:
            raise ConnectionError('bad request magic')
        err = 0
        if typ == CMD_READ:
            if off + ln > size:
                conn.sendall(struct.pack('>IIQ', SIMPLE_REPLY_MAGIC, EINVAL, handle))
                continue
            payload = os.pread(fd, ln, off)
            payload += b'\0' * (ln - len(payload))
            conn.sendall(struct.pack('>IIQ', SIMPLE_REPLY_MAGIC, 0, handle) + payload)
            nread += ln
            continue
        if typ == CMD_WRITE:
            payload = recvall(conn, ln)
            if ro:
                err = EPERM
            elif off + ln > size:
                err = EINVAL
            else:
                os.pwrite(fd, payload, off)
                nwrite += ln
                if cflag & CMD_FLAG_FUA:
                    maybe_fsync()
        elif typ == CMD_FLUSH:
            maybe_fsync()
        elif typ == CMD_TRIM:
            pass  # no portable hole punching on macOS; harmless no-op
        elif typ == CMD_DISC:
            log(f'{addr[0]} disconnect (read {nread >> 20} MiB, wrote {nwrite >> 20} MiB)')
            maybe_fsync(force=True)
            return
        else:
            err = EINVAL
        conn.sendall(struct.pack('>IIQ', SIMPLE_REPLY_MAGIC, err, handle))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('image')
    ap.add_argument('--host', default='0.0.0.0')
    ap.add_argument('--port', type=int, default=10809)
    ap.add_argument('--ro', action='store_true')
    ap.add_argument('--no-caffeinate', dest='caffeinate', action='store_false',
                    help='do not keep the Mac awake while a client is attached')
    ap.add_argument('--allow', default='192.168.7.0/24', help='only accept clients from this network')
    a = ap.parse_args()
    fd = os.open(a.image, os.O_RDONLY if a.ro else os.O_RDWR)
    size = os.fstat(fd).st_size
    lock = threading.Lock()  # one client at a time: two writers on one ext4 = corruption
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind((a.host, a.port))
    srv.listen(4)
    log(f'serving {a.image} ({size >> 20} MiB) on {a.host}:{a.port}')

    allow = ipaddress.ip_network(a.allow)
    active = {'conn': None, 'ip': None}
    active_mu = threading.Lock()

    def handle(conn, addr):
        if ipaddress.ip_address(addr[0]) not in allow:
            log(f'{addr[0]} rejected: not in {allow}')
            conn.close()
            return
        if not lock.acquire(blocking=False):
            # If the same tablet IP reconnects (e.g. after a reboot whose old
            # TCP socket hasn't timed out yet), evict the stale connection.
            evicted = False
            with active_mu:
                if active['ip'] == addr[0] and active['conn'] is not None:
                    log(f'{addr[0]} replacing stale session from same IP')
                    try:
                        active['conn'].shutdown(socket.SHUT_RDWR)
                    except OSError:
                        pass
                    evicted = True
            if not evicted or not lock.acquire(timeout=5.0):
                log(f'{addr[0]} rejected: another client is attached')
                conn.close()
                return
        with active_mu:
            active['conn'] = conn
            active['ip'] = addr[0]
        # keep the Mac awake while the tablet's root filesystem is attached
        awake = None
        if a.caffeinate:
            try:
                awake = subprocess.Popen(['/usr/bin/caffeinate', '-i', '-s'])
            except OSError as e:
                log(f'caffeinate failed: {e}')
        try:
            serve(conn, addr, fd, size, a.ro)
        except (ConnectionError, OSError) as e:
            log(f'{addr[0]} dropped: {e}')
            try:
                os.fsync(fd)
            except OSError:
                pass
        finally:
            with active_mu:
                if active['conn'] is conn:
                    active['conn'] = None
                    active['ip'] = None
            conn.close()
            if awake:
                awake.terminate()
            lock.release()

    while True:
        conn, addr = srv.accept()
        threading.Thread(target=handle, args=(conn, addr), daemon=True).start()


if __name__ == '__main__':
    main()
