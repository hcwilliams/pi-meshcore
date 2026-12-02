#include "DualRadio.h"

#if defined(ARDULINUX_PLATFORM) || defined(LINUX_PLATFORM) || defined(MESHCORE_HOST_TEST)

#include "SharedRadio.h"   // shared_radio::nowMillis()
#include <string.h>
#include <stdio.h>

DualRadio::DualRadio(mesh::Radio& main, const Hooks& hooks)
  : _main(main), _yagi(NULL), _hooks(hooks), _yagi_configured(false), _yagi_mode(false),
    _params_ok(false), _p_freq(0), _p_bw(0), _p_sf(0), _p_cr(0), _params_retry_at(0), _params_retry_wait(false),
    _params_applied(0), _send_via(NONE), _last_send_yagi(false), _last_rx_loop(false),
    _last_snr(0), _last_rssi(0), _n_recv(0), _n_sent(0), _dups(0), _echoes(0),
    _dup_yagi(false), _dup_snr(0), _dup_rssi(0), _seq(0), _seen_next(0), _sent_next(0) {
  memset(&_last_info, 0, sizeof(_last_info));
  memset(_held, 0, sizeof(_held));
  memset(_seen, 0, sizeof(_seen));
  memset(_sent, 0, sizeof(_sent));
  memset(_own, 0, sizeof(_own));
}

unsigned long DualRadio::now() const {
  return _hooks.now ? _hooks.now() : shared_radio::nowMillis();
}

void DualRadio::attachYagi(mesh::Radio* yagi) {
  _yagi = yagi;
  _yagi_configured = true;
  _yagi_error.clear();
  _params_ok = false;
  _params_retry_wait = false;
}

void DualRadio::begin() {
  _main.begin();
  // (the Yagi radio is begin()ed by whoever created it, before attachYagi())
}

// FNV-1a over the whole raw packet: the same transmission is byte for byte the same on both radios.
uint64_t DualRadio::fingerprint(const uint8_t* bytes, int len) {
  uint64_t h = 1469598103934665603ULL;
  for (int i = 0; i < len; i++) h = (h ^ bytes[i]) * 1099511628211ULL;
  return (h ^ (uint64_t)len) * 1099511628211ULL;
}

bool DualRadio::paramsCurrent() const {
  float f, b; uint8_t sf, cr; int8_t tx;
  if (!_hooks.hub_params || !_hooks.hub_params(f, b, sf, cr, tx)) return false;
  return f == _p_freq && b == _p_bw && sf == _p_sf && cr == _p_cr;
}

bool DualRadio::yagiReady() const {
  // checked against the hub's report again here, so a report that has just changed (and not yet been
  // applied by loop()) never lets a packet go out on the old settings
  return _yagi != NULL && _params_ok && paramsCurrent();
}

// The hub's settings are the only ones the Yagi radio uses. Offered at start and again whenever the report
// changes (also after a hub restart, as the report goes away and comes back).
void DualRadio::updateYagiParams() {
  if (_yagi == NULL) return;
  float f, b; uint8_t sf, cr; int8_t tx;
  if (!_hooks.hub_params || !_hooks.hub_params(f, b, sf, cr, tx)) {
    _params_ok = false;   // settings not known (any more): do not transmit on guesses
    return;
  }
  if (_params_ok && f == _p_freq && b == _p_bw && sf == _p_sf && cr == _p_cr) return;
  if (_send_via == YAGI) return;                       // never retune mid-transmission: next loop
  unsigned long t = now();
  if (_params_retry_wait && (long)(t - _params_retry_at) < 0) return;
  if (_hooks.yagi_set_params && _hooks.yagi_set_params(f, b, sf, cr)) {
    _p_freq = f; _p_bw = b; _p_sf = sf; _p_cr = cr;
    _params_ok = true;
    _params_retry_wait = false;
    _params_applied++;
  } else {
    _params_ok = false;
    _params_retry_wait = true;
    _params_retry_at = t + PARAMS_RETRY_MS;
  }
}

void DualRadio::loop() {
  _main.loop();
  if (_yagi) _yagi->loop();
#ifdef LINUX_RADIO_DIAG
  if (_yagi) {   // diagnostic: both noise floors twice a minute
    static unsigned long next_noise = 0;
    unsigned long t = now();
    if ((long)(t - next_noise) >= 0) {
      next_noise = t + 30000;
      printf("NOISE main=%d yagi=%d\n", _main.getNoiseFloor(), _yagi->getNoiseFloor());
      fflush(stdout);
    }
  }
#endif
  updateYagiParams();
}

// A copy of a packet this node sent through the Yagi radio, passed back by the hub because the repeater's radio heard it.
bool DualRadio::takeEcho(uint64_t print, unsigned long t) {
  for (int i = 0; i < 8; i++) {
    Print& e = _sent[i];
    if (e.used && e.print == print && t - e.at <= ECHO_WINDOW_MS) { e.used = false; return true; }
  }
  return false;
}

// Was this exact packet already handed on a moment ago, having been heard by the other radio only? Then this is its
// late second copy (it came after the wait for it was over), which must not become a second delivery.
bool DualRadio::takeDuplicate(uint8_t src, uint64_t print, unsigned long t) {
  for (int i = 0; i < 16; i++) {
    Print& e = _seen[i];
    if (e.used && e.print == print && e.src != src && t - e.at <= DUP_WINDOW_MS) { e.used = false; return true; }
  }
  return false;
}

void DualRadio::rememberHanded(uint8_t src, uint64_t print, unsigned long t) {
  Print& slot = _seen[_seen_next];
  slot.print = print; slot.at = t; slot.src = src; slot.used = true;
  _seen_next = (_seen_next + 1) % 16;
}

DualRadio::Held* DualRadio::freeSlot() {
  for (int i = 0; i < POOL_SLOTS; i++) if (!_held[i].used) return &_held[i];
  return NULL;
}

// Packets whose wait is over are complete as far as they will ever be: handed on as heard by one radio only.
void DualRadio::expireHeld(unsigned long t) {
  for (int i = 0; i < POOL_SLOTS; i++) {
    Held& h = _held[i];
    if (h.used && !h.ready && (long)(t - h.deadline) >= 0) {
      h.ready = true;
      rememberHanded(h.first, h.print, h.arrived);   // its copy may still turn up: that one is dropped
    }
  }
}

// Order is kept per radio: a packet that a radio heard later does not overtake an earlier one of the same radio that
// is still waiting for its copy (it waits for that one's deadline at most). Packets from the co-hosted repeater are never held.
bool DualRadio::blocked(const Held& h) const {
  if (h.loop) return false;
  for (int i = 0; i < POOL_SLOTS; i++) {
    const Held& o = _held[i];
    if (&o != &h && o.used && !o.ready && o.first == h.first && o.seq < h.seq) return true;
  }
  return false;
}

void DualRadio::setLast(const Held& h) {
  RxInfo& li = _last_info;
  li.src = h.loop ? MAIN_ONLY : h.heard[0] && h.heard[1] ? BOTH : h.heard[1] ? YAGI_ONLY : MAIN_ONLY;
  li.main_snr = h.snr[0]; li.main_rssi = h.rssi[0];
  li.yagi_snr = h.snr[1]; li.yagi_rssi = h.rssi[1];
  if (li.src == YAGI_ONLY) { li.main_snr = li.main_rssi = 0; }
  if (li.src == MAIN_ONLY) { li.yagi_snr = li.yagi_rssi = 0; }
  if (li.src == YAGI_ONLY || (li.src == BOTH && li.yagi_snr > li.main_snr)) { _last_snr = li.yagi_snr; _last_rssi = li.yagi_rssi; }
  else { _last_snr = li.main_snr; _last_rssi = li.main_rssi; }   // main alone, or both with main's SNR at least as good
  _last_rx_loop = h.loop;
}

bool DualRadio::getLastRxSource(uint8_t& src, int8_t& main_snr4, int8_t& main_rssi, int8_t& yagi_snr4, int8_t& yagi_rssi) const {
  if (_yagi == NULL) return false;
  const RxInfo& li = _last_info;
  src = li.src;
  main_snr4 = (int8_t)(li.main_snr * 4);
  main_rssi = (int8_t)li.main_rssi;
  yagi_snr4 = (int8_t)(li.yagi_snr * 4);
  yagi_rssi = (int8_t)li.yagi_rssi;
  return true;
}

// Reads one packet from radio idx (0 main, 1 Yagi) into the pool. Returns false when the radio had none.
// A copy of a packet already held for the other radio completes that one; echoes and late copies are dropped.
void DualRadio::noteOwnRepeater(uint64_t print, unsigned long t) {
  Print& e = _own[_own_next];
  e.print = print; e.at = t; e.src = 0; e.used = true;
  _own_next = (_own_next + 1) % 16;
}

bool DualRadio::wasOwnRepeater(uint64_t print, unsigned long t) const {
  for (int i = 0; i < 16; i++) {
    const Print& e = _own[i];
    if (e.used && e.print == print && t - e.at <= 5000) return true;
  }
  return false;
}

bool DualRadio::ingest(int idx, int sz) {
  Held* h = freeSlot();   // (the caller made sure there is one)
  mesh::Radio* r = idx == 0 ? &_main : _yagi;
  int n = r->recvRaw(h->data, sz < (int)sizeof(h->data) ? sz : (int)sizeof(h->data));
  if (n <= 0) return false;
  float snr = r->getLastSNR(), rssi = r->getLastRSSI();
  bool loop = idx == 0 && _hooks.main_loopback && _hooks.main_loopback();
  uint64_t print = fingerprint(h->data, n);
#ifdef LINUX_RADIO_DIAG
  if (_yagi != NULL) {   // diagnostic: every reception on either radio, including the copy that is merged or dropped
    printf("RX2 %s%s len=%d snr=%.2f rssi=%.0f fp=%08x\n", idx == 1 ? "yagi" : "main", loop ? "-loop" : "", n, snr, rssi,
           (unsigned)(print & 0xFFFFFFFFu));
    fflush(stdout);
  }
#endif
  unsigned long t = now();
  if (loop) {
    noteOwnRepeater(print, t);
    for (int i = 0; i < POOL_SLOTS; i++) {   // the Yagi's on-air copy of it, if that came in first
      Held& o = _held[i];
      if (o.used && !o.ready && !o.loop && o.first == 1 && o.print == print && o.n == n) { o.used = false; _own_drops++; }
    }
  }
  if (!loop) {   // a packet the co-hosted node sent is never a duplicate of something heard on air
    if (idx == 0 && takeEcho(print, t)) { _echoes++; return true; }
    if (idx == 1 && wasOwnRepeater(print, t)) { _own_drops++; return true; }   // the Yagi hearing our own repeater
    for (int i = 0; i < POOL_SLOTS; i++) {   // the other radio's copy of a packet held for it
      Held& o = _held[i];
      if (o.used && !o.ready && !o.loop && o.print == print && o.n == n && !o.heard[idx]) {
        o.heard[idx] = true; o.snr[idx] = snr; o.rssi[idx] = rssi;
        o.ready = true;
        _dups++;
        _dup_yagi = idx == 1; _dup_snr = snr; _dup_rssi = rssi;
        return true;
      }
    }
    if (takeDuplicate(idx, print, t)) {   // too late for its pair: that one has gone on as single-radio
      _dups++;
      _dup_yagi = idx == 1; _dup_snr = snr; _dup_rssi = rssi;
      return true;
    }
  }
  memset(h->heard, 0, sizeof(h->heard));
  h->used = true;
  h->loop = loop;
  h->first = (uint8_t)idx;
  h->n = n;
  h->seq = _seq++;
  h->arrived = t;
  h->print = print;
  h->snr[0] = h->snr[1] = h->rssi[0] = h->rssi[1] = 0;
  h->heard[idx] = true; h->snr[idx] = snr; h->rssi[idx] = rssi;
  // held for the other radio's copy; nothing is held when there is no Yagi radio, nor a packet from the co-hosted repeater
  bool hold = _yagi != NULL && !loop;
  h->ready = !hold;
  h->deadline = t + (idx == 1 ? PAIR_WAIT_MS : MAIN_WAIT_MS);
  if (hold) letOldestGoIfTooMany();
  return true;
}

// More than HOLD_SLOTS packets waiting for a copy: the one waiting longest goes on now, as heard by one radio only.
void DualRadio::letOldestGoIfTooMany() {
  int held = 0;
  Held* oldest = NULL;
  for (int i = 0; i < POOL_SLOTS; i++) {
    Held& o = _held[i];
    if (!o.used || o.ready) continue;
    held++;
    if (oldest == NULL || (int32_t)(o.seq - oldest->seq) < 0) oldest = &o;
  }
  if (held > HOLD_SLOTS && oldest != NULL) {
    oldest->ready = true;
    rememberHanded(oldest->first, oldest->print, oldest->arrived);   // its copy may still turn up: that one is dropped
  }
}

int DualRadio::deliver(uint8_t* bytes, int sz) {
  Held* best = NULL;
  for (int i = 0; i < POOL_SLOTS; i++) {
    Held& h = _held[i];
    if (!h.used || !h.ready || blocked(h)) continue;
    if (best == NULL || (int32_t)(h.seq - best->seq) < 0) best = &h;
  }
  if (best == NULL) return 0;
  int n = best->n;
  if (n > sz) { best->used = false; return 0; }   // (cannot happen: the caller's buffer is the largest packet)
  memcpy(bytes, best->data, n);
  setLast(*best);
#ifdef LINUX_RADIO_DIAG
  if (_yagi != NULL) {
    printf("RX2 deliver %s len=%d held=%lums main=%.2f/%.0f yagi=%.2f/%.0f fp=%08x\n",
           _last_info.src == BOTH ? "both" : _last_info.src == YAGI_ONLY ? "yagi-only" : best->loop ? "main-loop" : "main-only", n,
           now() - best->arrived, _last_info.main_snr, _last_info.main_rssi, _last_info.yagi_snr, _last_info.yagi_rssi,
           (unsigned)(best->print & 0xFFFFFFFFu));
    fflush(stdout);
  }
#endif
  best->used = false;
  _n_recv++;
  return n;
}

// No Yagi radio: exactly what the shared radio gives, nothing held, nothing compared.
int DualRadio::recvPassThrough(uint8_t* bytes, int sz) {
  int n = _main.recvRaw(bytes, sz);
  if (n <= 0) return 0;
  Held h;
  memset(&h, 0, sizeof(h));
  h.loop = _hooks.main_loopback && _hooks.main_loopback();
  h.heard[0] = true; h.snr[0] = _main.getLastSNR(); h.rssi[0] = _main.getLastRSSI();
  setLast(h);
  _n_recv++;
  return n;
}

// One packet per call, or 0 when none is ready.
//
// With a Yagi radio, both radios are read on every call (up to a few packets each, so neither backs up) into a small pool.
// A packet that one radio heard is held there for the other radio's copy, for PAIR_WAIT_MS when the Yagi radio heard it first
// and MAIN_WAIT_MS when main did; when the copy comes the two are merged and released at once (BOTH), when the wait ends the
// packet goes on as heard by one radio only. Nothing is ever delivered twice, and a copy that comes after its wait was over is
// dropped for DUP_WINDOW_MS. Packets from the co-hosted repeater are never held or compared.
//
// Why the second copy is dropped here rather than left to the Mesh: Mesh::onRecvPacket() ignores a packet
// whose hash is in the seen-table (SimpleMeshTables), so nothing is delivered or acknowledged twice for most
// kinds. But Dispatcher::checkRecv() logs, counts and times the packet (logRxRaw/logRx, n_recv_*, rx_air_time)
// BEFORE the Mesh sees it, which would give the packet log, the statistics and the airtime a second entry, and
// Mesh::onRecvPacket() acts on an early direct-route ACK and on a trace before any seen-table check.
int DualRadio::recvRaw(uint8_t* bytes, int sz) {
  if (_yagi == NULL && !anyHeld()) return recvPassThrough(bytes, sz);

  // (read first, expire after: a copy that is already waiting in the other radio's queue merges rather than arriving "late")
  // The Yagi radio is read first: when both heard a packet it is the one that has it first.
  for (int round = 0; round < 8; round++) {
    bool got = false;
    for (int idx = 1; idx >= 0; idx--) {   // 1 Yagi, 0 main
      if (idx == 1 && (_yagi == NULL || _send_via == YAGI)) continue;   // a radio that is transmitting is not read
      if (freeSlot() == NULL) { round = 8; break; }                      // no room: what is waiting stays in the radios' queues
      if (ingest(idx, sz)) got = true;
    }
    if (!got) break;
  }
  expireHeld(now());
  return deliver(bytes, sz);
}

bool DualRadio::startSendRaw(const uint8_t* bytes, int len) {
  if (_send_via != NONE) return false;   // one send at a time (the Dispatcher never does this)
  bool yagi = _yagi_mode && yagiReady();   // the mode is read here and only here: a change later does not move this send
  if (yagi) {
    if (!_yagi->startSendRaw(bytes, len)) return false;   // not retried on main: the user asked for the Yagi
    _send_via = YAGI;
    Print& e = _sent[_sent_next];
    e.print = fingerprint(bytes, len); e.at = now(); e.src = 1; e.used = true;
    _sent_next = (_sent_next + 1) % 8;
  } else {
    if (!_main.startSendRaw(bytes, len)) return false;
    _send_via = MAIN;
  }
  _last_send_yagi = yagi;
  return true;
}

bool DualRadio::isSendComplete() {
  if (_send_via == YAGI) return _yagi->isSendComplete();
  if (_send_via == MAIN) return _main.isSendComplete();
  return false;
}

void DualRadio::onSendFinished() {
  if (_send_via == YAGI) _yagi->onSendFinished();
  else if (_send_via == MAIN) _main.onSendFinished();
  else return;
  _send_via = NONE;
  _n_sent++;
}

void DualRadio::triggerNoiseFloorCalibrate(int threshold) {
  _main.triggerNoiseFloorCalibrate(threshold);
  if (_yagi) _yagi->triggerNoiseFloorCalibrate(threshold);
}

void DualRadio::setCADEnabled(bool enable) {
  _main.setCADEnabled(enable);
  if (_yagi) _yagi->setCADEnabled(enable);
}

void DualRadio::resetAGC() {
  _main.resetAGC();
  if (_yagi && _send_via != YAGI) _yagi->resetAGC();
}

bool DualRadio::isInRecvMode() const {
  return _main.isInRecvMode() && (_yagi == NULL || _yagi->isInRecvMode());
}

bool DualRadio::isReceiving() {
  if (_main.isReceiving()) return true;
  return _yagi != NULL && _yagi->isReceiving();
}

#endif
