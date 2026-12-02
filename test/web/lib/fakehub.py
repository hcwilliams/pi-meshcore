"""A fake shared-radio hub (src/helpers/linux/SharedRadio.h, PROTOCOL_VER 1).

meshcored-companion, built with LINUX_SHARED_RADIO_CLIENT, uses the repeater daemon's radio through a
Unix SOCK_SEQPACKET socket (radio_share_path). This hub stands in for the repeater daemon: it accepts
one companion per socket path ("port"), answers every transmission at once with TX_DONE ok, logs what
was transmitted, and hands packets to other ports or injects packets of its own as if heard on air.

Messages (first byte):  hub -> client: 'P' Params, 'R' RxHeader + raw packet, 'D' seq ok, 'S' State
                        client -> hub: 'T' seq + raw packet
"""
import heapq, os, select, socket, struct, threading, time

PROTOCOL_VER = 1
PARAMS_FMT = '<BBBBb3xff256I'      # type ver sf cr tx_power reserved[3] freq bw airtime_ms[256]  (1040 bytes)
RX_FMT = '<BBhf'                   # type loopback rssi snr                                         (8 bytes)
STATE_FMT = '<BBh'                 # type busy noise_floor                                          (4 bytes)

import mc


class FakeHub:
    def __init__(self, airtime_ms=lambda n: 5 + n // 8, freq=910.525, bw=62.5, sf=7, cr=5, tx_power=22):
        self.params = struct.pack(PARAMS_FMT, ord('P'), PROTOCOL_VER, sf, cr, tx_power, freq, bw,
                                  *[airtime_ms(i) for i in range(256)])
        assert len(self.params) == 1040
        self.lock = threading.RLock()
        self.ports = {}            # name -> {'path', 'listen', 'client'}
        self.txlog = []            # {'t', 'src', 'raw', 'p'}
        self.rxlog = []            # {'t', 'dst', 'raw', 'p'}  everything handed to a port
        self.route = self.broadcast   # policy: (src, raw) -> [(dst, raw, delay_s)]
        self._timers = []          # heap of (when, seq, fn)
        self._seq = 0
        self._stop = False
        self._wake_r, self._wake_w = os.pipe()
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()

    # ---- set-up
    def add_port(self, name, path):
        if os.path.exists(path):
            os.unlink(path)
        s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        s.bind(path)
        s.listen(1)
        s.setblocking(False)
        with self.lock:
            self.ports[name] = {'path': path, 'listen': s, 'client': None}
        self._wake()
        return path

    def connected(self, name):
        with self.lock:
            return self.ports[name]['client'] is not None

    def wait_connected(self, name, timeout=10):
        end = time.time() + timeout
        while time.time() < end:
            if self.connected(name):
                return True
            time.sleep(0.05)
        return False

    def close(self):
        self._stop = True
        self._wake()
        self.thread.join(3)
        with self.lock:
            for p in self.ports.values():
                for s in (p['client'], p['listen']):
                    if s:
                        s.close()
                try:
                    os.unlink(p['path'])
                except OSError:
                    pass

    # ---- policies
    def broadcast(self, src, raw):
        """Default: every other port hears it at once, unchanged."""
        return [(dst, raw, 0) for dst in self.ports if dst != src]

    def drop_all(self, src, raw):
        return []

    # ---- inject and observe
    def inject(self, dst, raw, snr=8.0, rssi=-60, loopback=False, delay=0):
        self._later(delay, lambda: self._deliver(dst, bytes(raw), snr, rssi, loopback))

    def tx(self, src=None, ptype=None, since=0):
        with self.lock:
            return [e for e in self.txlog if (src is None or e['src'] == src) and (ptype is None or e['p']['type'] == ptype) and e['t'] >= since]

    def wait_tx(self, src=None, ptype=None, count=1, timeout=10, since=0, pred=None):
        end = time.time() + timeout
        while True:
            got = [e for e in self.tx(src, ptype, since) if pred is None or pred(e)]
            if len(got) >= count or time.time() >= end:
                return got
            time.sleep(0.02)

    def clear(self):
        with self.lock:
            self.txlog.clear()
            self.rxlog.clear()

    # ---- internals
    def _wake(self):
        try:
            os.write(self._wake_w, b'x')
        except OSError:
            pass

    def _later(self, delay, fn):
        with self.lock:
            self._seq += 1
            heapq.heappush(self._timers, (time.time() + delay, self._seq, fn))
        self._wake()

    def _send(self, name, msg):
        with self.lock:
            c = self.ports[name]['client']
            if c is None:
                return False
            try:
                c.send(msg)
                return True
            except OSError:
                self._drop(name)
                return False

    def _drop(self, name):
        c = self.ports[name]['client']
        if c:
            c.close()
        self.ports[name]['client'] = None

    def _deliver(self, dst, raw, snr, rssi, loopback):
        with self.lock:
            if dst not in self.ports:
                return
            self.rxlog.append({'t': time.time(), 'dst': dst, 'raw': raw, 'p': mc.packet_info(raw)})
        self._send(dst, struct.pack(RX_FMT, ord('R'), 1 if loopback else 0, int(rssi), float(snr)) + raw)

    def _on_tx(self, src, seq, raw):
        now = time.time()
        with self.lock:
            self.txlog.append({'t': now, 'src': src, 'raw': raw, 'p': mc.packet_info(raw)})
        self._send(src, bytes([ord('D'), seq, 1]))
        try:
            plan = self.route(src, raw)
        except Exception as e:   # a broken policy must not kill the hub
            print('fakehub: route policy failed:', repr(e))
            plan = []
        for item in plan:
            dst, pkt, delay = item[:3]
            snr = item[3] if len(item) > 3 else 8.0
            self._later(delay, lambda d=dst, r=pkt, s=snr: self._deliver(d, bytes(r), s, -60, False))

    def _run(self):
        last_state = 0
        while not self._stop:
            with self.lock:
                fds = [self._wake_r]
                for p in self.ports.values():
                    fds.append(p['listen'])
                    if p['client']:
                        fds.append(p['client'])
                wait = 0.2
                if self._timers:
                    wait = max(0, min(wait, self._timers[0][0] - time.time()))
            r, _, _ = select.select(fds, [], [], wait)
            if self._wake_r in r:
                os.read(self._wake_r, 4096)
            with self.lock:
                for name, p in self.ports.items():
                    if p['listen'] in r:
                        try:
                            c, _ = p['listen'].accept()
                        except OSError:
                            continue
                        if p['client']:
                            p['client'].close()   # newest connection wins, as in SharedRadioHub
                        p['client'] = c
                        self._send(name, self.params)
                        self._send(name, struct.pack(STATE_FMT, ord('S'), 0, -110))
                    if p['client'] and p['client'] in r:
                        try:
                            m = p['client'].recv(2 + 255 + 8)
                        except OSError:
                            m = b''
                        if not m:
                            self._drop(name)
                        elif m[0] == ord('T') and len(m) > 2:
                            self._on_tx(name, m[1], m[2:])
            due = []
            with self.lock:
                while self._timers and self._timers[0][0] <= time.time():
                    due.append(heapq.heappop(self._timers)[2])
            for fn in due:
                try:
                    fn()
                except Exception as e:
                    print('fakehub: timer failed:', repr(e))
            if time.time() - last_state > 1:
                last_state = time.time()
                with self.lock:
                    for name, p in self.ports.items():
                        if p['client']:
                            self._send(name, struct.pack(STATE_FMT, ord('S'), 0, -110))
