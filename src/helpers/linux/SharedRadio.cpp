#include "SharedRadio.h"

#if defined(ARDULINUX_PLATFORM) || defined(LINUX_PLATFORM) || defined(MESHCORE_HOST_TEST)

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

using namespace shared_radio;

#define PARAMS_RESEND_MILLIS     10000   // airtime table is refreshed this often
#define STATE_CHECK_MILLIS       25
#define STATE_FORCE_MILLIS       1000
#define CLIENT_BUSY_MAX_MILLIS   4000    // same limit the Dispatcher uses before forcing a send
#define CLIENT_RECONNECT_MILLIS  2000

unsigned long shared_radio::nowMillis() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (unsigned long)ts.tv_sec * 1000UL + ts.tv_nsec / 1000000UL;
}

static bool hasPassed(unsigned long deadline) {
  return (long)(nowMillis() - deadline) >= 0;
}

static bool fillAddr(struct sockaddr_un& addr, const char* path) {
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  if (strlen(path) >= sizeof(addr.sun_path)) return false;
  strcpy(addr.sun_path, path);
  return true;
}

// ---------------------------------------------------------------- hub

SharedRadioHub::SharedRadioHub(mesh::Radio& inner) : _inner(&inner) {
  _listen_fd = _client_fd = -1;
  _freq = _bw = 0;
  _sf = _cr = 0;
  _tx_power = 0;
  _params_dirty = false;
  _next_params_at = 0;
  _host_tx = false;
  _host_tx_done = false;
  _client_tx_active = false;
  _client_tx_deadline = 0;
  memset(_from_client, 0, sizeof(_from_client));
  _from_client_next = 0;
  _client_wait_start = 0;
  _last_rx_loopback = false;
  _last_busy = _channel_busy = false;
  _next_state_check = _next_state_force = 0;
}

SharedRadioHub::~SharedRadioHub() {
  close();
}

bool SharedRadioHub::listen(const char* path) {
  if (path == NULL || *path == 0) return false;

  struct sockaddr_un addr;
  if (!fillAddr(addr, path)) {
    fprintf(stderr, "shared radio: socket path too long: %s\n", path);
    return false;
  }

  int fd = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (fd < 0) {
    fprintf(stderr, "shared radio: socket(): %s\n", strerror(errno));
    return false;
  }
  ::unlink(path);   // a previous run's socket
  mode_t old_mask = ::umask(0117);   // socket is created rw for owner and group only
  int rc = ::bind(fd, (struct sockaddr*)&addr, sizeof(addr));
  ::umask(old_mask);
  if (rc != 0 || ::listen(fd, 1) != 0) {
    fprintf(stderr, "shared radio: cannot listen on %s: %s\n", path, strerror(errno));
    ::close(fd);
    return false;
  }
  _listen_fd = fd;
  _path = path;
  return true;
}

void SharedRadioHub::close() {
  dropClient();
  if (_listen_fd >= 0) {
    ::close(_listen_fd);
    _listen_fd = -1;
    ::unlink(_path.c_str());
  }
}

void SharedRadioHub::setReportedParams(float freq, float bw, uint8_t sf, uint8_t cr, int8_t tx_power) {
  if (freq != _freq || bw != _bw || sf != _sf || cr != _cr || tx_power != _tx_power) {
    _freq = freq; _bw = bw; _sf = sf; _cr = cr; _tx_power = tx_power;
    _params_dirty = true;
  }
}

bool SharedRadioHub::sendMsg(const void* msg, size_t len) {
  if (_client_fd < 0) return false;
  ssize_t n = ::send(_client_fd, msg, len, MSG_NOSIGNAL | MSG_DONTWAIT);
  if (n == (ssize_t)len) return true;
  if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return false;   // client is not keeping up: drop this message
  dropClient();
  return false;
}

void SharedRadioHub::sendParams() {
  Params p;
  memset(&p, 0, sizeof(p));
  p.type = MSG_PARAMS;
  p.ver = PROTOCOL_VER;
  p.freq = _freq; p.bw = _bw; p.sf = _sf; p.cr = _cr; p.tx_power = _tx_power;
  for (int i = 0; i <= MAX_PKT; i++) {
    p.airtime_ms[i] = _inner->getEstAirtimeFor(i);
  }
  sendMsg(&p, sizeof(p));
  _params_dirty = false;
  _next_params_at = nowMillis() + PARAMS_RESEND_MILLIS;
}

void SharedRadioHub::sendRx(const uint8_t* bytes, int len, float snr, float rssi, bool loopback) {
  if (_client_fd < 0 || len <= 0 || len > MAX_PKT) return;
  uint8_t buf[sizeof(RxHeader) + MAX_PKT];
  RxHeader hdr;
  hdr.type = MSG_RX;
  hdr.loopback = loopback ? 1 : 0;
  hdr.rssi = (int16_t)rssi;
  hdr.snr = snr;
  memcpy(buf, &hdr, sizeof(hdr));
  memcpy(&buf[sizeof(hdr)], bytes, len);
  sendMsg(buf, sizeof(hdr) + len);
}

void SharedRadioHub::sendTxDone(uint8_t seq, bool ok) {
  uint8_t msg[3] = { MSG_TX_DONE, seq, (uint8_t)(ok ? 1 : 0) };
  sendMsg(msg, sizeof(msg));
}

void SharedRadioHub::acceptClient() {
  int fd = ::accept4(_listen_fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
  if (fd < 0) return;
  dropClient();   // newest connection wins (e.g. the companion restarted)
  _client_fd = fd;
  _next_state_check = _next_state_force = 0;
  sendParams();
}

void SharedRadioHub::dropClient() {
  if (_client_fd >= 0) {
    ::close(_client_fd);
    _client_fd = -1;
  }
  _client_txq.clear();   // a transmission already on air is left to finish
  _client_wait_start = 0;
}

void SharedRadioHub::readClient() {
  uint8_t buf[2 + MAX_PKT + 8];
  for (int i = 0; i < 8 && _client_fd >= 0; i++) {
    ssize_t n = ::recv(_client_fd, buf, sizeof(buf), MSG_DONTWAIT);
    if (n < 0) {
      if (errno != EAGAIN && errno != EWOULDBLOCK) dropClient();
      return;
    }
    if (n == 0) { dropClient(); return; }   // peer closed

    if (buf[0] == MSG_TX && n > 2 && n - 2 <= MAX_PKT) {
      Pkt* slot = _client_txq.push();
      if (slot == NULL) {
        sendTxDone(buf[1], false);   // queue full
      } else {
        slot->seq = buf[1];
        slot->len = (uint8_t)(n - 2);
        memcpy(slot->data, &buf[2], n - 2);
      }
    }
  }
}

void SharedRadioHub::serviceClientTx() {
  if (_client_tx_active) {
    bool done = _inner->isSendComplete();
    if (done || hasPassed(_client_tx_deadline)) {
      _inner->onSendFinished();
      _client_tx_active = false;
      sendTxDone(_client_tx_pkt.seq, done);
      if (done) {
        // let the host node hear what its neighbour just said
        Pkt* slot = _to_host.push();
        if (slot) *slot = _client_tx_pkt;
      }
    }
    return;
  }

  Pkt* next = _client_txq.front();
  if (next == NULL || _host_tx) return;

  if (_inner->isReceiving()) {   // wait for a clear channel, but not forever
    if (_client_wait_start == 0) _client_wait_start = nowMillis();
    if (nowMillis() - _client_wait_start < CLIENT_BUSY_MAX_MILLIS) return;
  }
  _client_wait_start = 0;

  _client_tx_pkt = *next;
  _client_txq.pop();
  if (_inner->startSendRaw(_client_tx_pkt.data, _client_tx_pkt.len)) {
    _client_tx_active = true;
    _client_tx_deadline = nowMillis() + _inner->getEstAirtimeFor(_client_tx_pkt.len) * 3 / 2 + 50;
  } else {
    _inner->onSendFinished();   // puts the radio back into receive
    sendTxDone(_client_tx_pkt.seq, false);
  }
}

void SharedRadioHub::publishState() {
  // asking the radio whether the channel is busy costs SPI traffic, so that part is sampled
  if (hasPassed(_next_state_check)) {
    _next_state_check = nowMillis() + STATE_CHECK_MILLIS;
    _channel_busy = _inner->isReceiving();
  }

  bool busy = _host_tx || _client_tx_active || _channel_busy;
  if (busy != _last_busy || hasPassed(_next_state_force)) {
    State st;
    st.type = MSG_STATE;
    st.busy = busy ? 1 : 0;
    st.noise_floor = (int16_t)_inner->getNoiseFloor();
    sendMsg(&st, sizeof(st));
    _last_busy = busy;
    _next_state_force = nowMillis() + STATE_FORCE_MILLIS;
  }
}

void SharedRadioHub::loop() {
  _inner->loop();
  if (_listen_fd < 0) return;

  acceptClient();
  if (_client_fd >= 0) readClient();
  serviceClientTx();
  if (_client_fd >= 0) {
    if (_params_dirty || hasPassed(_next_params_at)) sendParams();
    publishState();
  }
}

int SharedRadioHub::recvRaw(uint8_t* bytes, int sz) {
  if (_client_tx_active) return 0;   // the radio is transmitting

  Pkt* pending = _to_host.front();
  if (pending) {
    int len = pending->len;
    if (len > sz) len = 0;   // cannot happen with the Dispatcher's buffer; drop rather than truncate
    memcpy(bytes, pending->data, len);
    _to_host.pop();
    _last_rx_loopback = true;
    noteFromClient(bytes, len);
    return len;
  }

  int len = _inner->recvRaw(bytes, sz);
  if (len > 0) {
    _last_rx_loopback = false;
    sendRx(bytes, len, _inner->getLastSNR(), _inner->getLastRSSI(), false);
  }
  return len;
}

static uint64_t packetPrint(uint8_t payload_type, const uint8_t* payload, int len) {   // FNV-1a
  uint64_t h = 1469598103934665603ULL;
  h = (h ^ payload_type) * 1099511628211ULL;
  for (int i = 0; i < len; i++) h = (h ^ payload[i]) * 1099511628211ULL;
  return h;
}

// raw packet layout: header, [4 bytes of transport codes], path length, path, payload
void SharedRadioHub::noteFromClient(const uint8_t* raw, int len) {
  if (len < 2) return;
  uint8_t route = raw[0] & 3, type = (raw[0] >> 2) & 15;
  int i = 1;
  if (route == 0 || route == 3) i += 4;
  if (i >= len) return;
  int path_bytes = (raw[i] & 63) * ((raw[i] >> 6) + 1);
  i += 1 + path_bytes;
  if (i > len) return;
  _from_client[_from_client_next].print = packetPrint(type, raw + i, len - i);
  _from_client[_from_client_next].at = nowMillis();
  _from_client_next = (_from_client_next + 1) % 16;
}

bool SharedRadioHub::cameFromClient(uint8_t payload_type, const uint8_t* payload, int len) const {
  uint64_t print = packetPrint(payload_type, payload, len);
  unsigned long now = nowMillis();
  for (int i = 0; i < 16; i++) {
    if (_from_client[i].at != 0 && _from_client[i].print == print && now - _from_client[i].at < 30000) return true;
  }
  return false;
}

bool SharedRadioHub::startSendRaw(const uint8_t* bytes, int len) {
  if (_client_tx_active) return false;

  bool ok = _inner->startSendRaw(bytes, len);
  if (ok) {
    _host_tx = true;
    _host_tx_done = false;
    _host_tx_pkt.len = (uint8_t)(len > MAX_PKT ? 0 : len);
    memcpy(_host_tx_pkt.data, bytes, _host_tx_pkt.len);
  }
  return ok;
}

void SharedRadioHub::onSendFinished() {
  if (_host_tx && !_host_tx_done) _host_tx_done = _inner->isSendComplete();
  _inner->onSendFinished();
  if (_host_tx) {
    _host_tx = false;
    // only what went out: a send the dispatcher gave up on was not heard by anyone
    if (_host_tx_done) sendRx(_host_tx_pkt.data, _host_tx_pkt.len, LOOPBACK_SNR, LOOPBACK_RSSI, true);
    _host_tx_done = false;
  }
}

float SharedRadioHub::getLastRSSI() const {
  return _last_rx_loopback ? LOOPBACK_RSSI : _inner->getLastRSSI();
}

float SharedRadioHub::getLastSNR() const {
  return _last_rx_loopback ? LOOPBACK_SNR : _inner->getLastSNR();
}

// ---------------------------------------------------------------- client

SharedRadioClient::SharedRadioClient() {
  _fd = -1;
  _last_loopback = false;
  _next_connect_at = 0;
  _have_params = false;
  memset(&_params, 0, sizeof(_params));
  _busy = false;
  _noise_floor = 0;
  _last_snr = _last_rssi = 0;
  _tx_pending = _tx_done = false;
  _tx_seq = 0;
  _n_recv = _n_sent = 0;
}

SharedRadioClient::~SharedRadioClient() {
  disconnect();
}

bool SharedRadioClient::connectTo(const char* path) {
  _path = path ? path : "";
  tryConnect();
  return _fd >= 0;
}

void SharedRadioClient::tryConnect() {
  _next_connect_at = nowMillis() + CLIENT_RECONNECT_MILLIS;

  struct sockaddr_un addr;
  if (_path.empty() || !fillAddr(addr, _path.c_str())) return;

  int fd = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
  if (fd < 0) return;
  if (::connect(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0) {
    ::close(fd);
    return;
  }
  ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  _fd = fd;
  _busy = false;
}

void SharedRadioClient::disconnect() {
  if (_fd >= 0) {
    ::close(_fd);
    _fd = -1;
  }
  _next_connect_at = nowMillis() + CLIENT_RECONNECT_MILLIS;
}

bool SharedRadioClient::getHubParams(float& freq, float& bw, uint8_t& sf, uint8_t& cr, int8_t& tx_power) const {
  if (!_have_params) return false;
  freq = _params.freq; bw = _params.bw; sf = _params.sf; cr = _params.cr; tx_power = _params.tx_power;
  return true;
}

void SharedRadioClient::readHub() {
  uint8_t buf[sizeof(Params) + 16];
  for (int i = 0; i < 16 && _fd >= 0; i++) {
    ssize_t n = ::recv(_fd, buf, sizeof(buf), MSG_DONTWAIT);
    if (n < 0) {
      if (errno != EAGAIN && errno != EWOULDBLOCK) disconnect();
      return;
    }
    if (n == 0) { disconnect(); return; }

    switch (buf[0]) {
      case MSG_PARAMS:
        if (n == (ssize_t)sizeof(Params) && buf[1] == PROTOCOL_VER) {
          memcpy(&_params, buf, sizeof(Params));
          _have_params = true;
        } else {
          fprintf(stderr, "shared radio: hub speaks a different protocol version; rebuild both daemons\n");
          disconnect();
        }
        break;
      case MSG_RX:
        if (n > (ssize_t)sizeof(RxHeader) && n - sizeof(RxHeader) <= MAX_PKT) {
          RxHeader hdr;
          memcpy(&hdr, buf, sizeof(hdr));
          Pkt* slot = _rxq.push();
          if (slot) {   // else: queue full, packet lost
            slot->len = (uint8_t)(n - sizeof(hdr));
            slot->snr = hdr.snr;
            slot->rssi = hdr.rssi;
            slot->loopback = hdr.loopback;
            memcpy(slot->data, &buf[sizeof(hdr)], slot->len);
          }
        }
        break;
      case MSG_TX_DONE:
        if (n >= 3 && _tx_pending && buf[1] == _tx_seq) {
          _tx_done = true;
          if (buf[2]) _n_sent++;
        }
        break;
      case MSG_STATE:
        if (n == (ssize_t)sizeof(State)) {
          State st;
          memcpy(&st, buf, sizeof(st));
          _busy = st.busy != 0;
          _noise_floor = st.noise_floor;
        }
        break;
    }
  }
}

void SharedRadioClient::loop() {
  if (_fd < 0) {
    if (hasPassed(_next_connect_at)) tryConnect();
    if (_fd < 0) return;
  }
  readHub();
}

int SharedRadioClient::recvRaw(uint8_t* bytes, int sz) {
  Pkt* p = _rxq.front();
  if (p == NULL) return 0;

  int len = p->len;
  if (len > sz) len = 0;
  memcpy(bytes, p->data, len);
  _last_snr = p->snr;
  _last_rssi = p->rssi;
  _last_loopback = p->loopback != 0;
  _rxq.pop();
  if (len > 0) _n_recv++;
  return len;
}

uint32_t SharedRadioClient::getEstAirtimeFor(int len_bytes) {
  if (!_have_params) return 500;   // nothing sensible to say yet; no transmit is possible either
  if (len_bytes < 0) len_bytes = 0;
  if (len_bytes > MAX_PKT) len_bytes = MAX_PKT;
  return _params.airtime_ms[len_bytes];
}

// Same scoring as RadioLibWrapper::packetScoreInt(), using the hub's SF.
float SharedRadioClient::packetScore(float snr, int packet_len) {
  static const float snr_threshold[] = { -7.5f, -10.0f, -12.5f, -15.0f, -17.5f, -20.0f };   // SF7..SF12
  int sf = _have_params ? _params.sf : 10;
  if (sf < 7 || sf > 12) return 0.0f;
  if (snr < snr_threshold[sf - 7]) return 0.0f;

  float success_rate = (snr - snr_threshold[sf - 7]) / 10.0f;
  float collision_penalty = 1.0f - (packet_len / 256.0f);
  float score = success_rate * collision_penalty;
  return score < 0.0f ? 0.0f : (score > 1.0f ? 1.0f : score);
}

bool SharedRadioClient::startSendRaw(const uint8_t* bytes, int len) {
  if (_fd < 0 || len <= 0 || len > MAX_PKT) return false;

  uint8_t buf[2 + MAX_PKT];
  buf[0] = MSG_TX;
  buf[1] = ++_tx_seq;
  memcpy(&buf[2], bytes, len);
  ssize_t n = ::send(_fd, buf, 2 + len, MSG_NOSIGNAL | MSG_DONTWAIT);
  if (n != 2 + len) {
    if (!(n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))) disconnect();
    return false;
  }
  _tx_pending = true;
  _tx_done = false;
  return true;
}

uint32_t SharedRadioClient::getRngSeed() {
  uint32_t seed = 0;
  int fd = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
  if (fd >= 0) {
    if (::read(fd, &seed, sizeof(seed)) != (ssize_t)sizeof(seed)) seed = 0;
    ::close(fd);
  }
  if (seed == 0) seed = (uint32_t)nowMillis() ^ (uint32_t)::getpid();
  return seed;
}

#endif
