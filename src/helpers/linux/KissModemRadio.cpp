#include "KissModemRadio.h"

#if defined(ARDULINUX_PLATFORM) || defined(LINUX_PLATFORM) || defined(MESHCORE_HOST_TEST)

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

using namespace kiss_radio;

#define OPEN_BACKOFF_MIN_MS      500
#define OPEN_BACKOFF_MAX_MS      5000
#define CONFIG_TIMEOUT_MS        3000    // resend the configuration if the modem has not acknowledged it
#define CONFIG_MAX_ATTEMPTS      3
#define LIVENESS_TIMEOUT_MS      5000    // we poll every 50 ms, so total silence means the modem is gone
#define CHAN_POLL_MS             50
#define SLOW_POLL_MS             5000    // noise floor, stats, and a check that the modem still has our settings
#define META_WAIT_MS             100     // how long a data frame waits for its RxMeta
#define OUT_MAX_BYTES            8192

static unsigned long (*g_clock)() = NULL;

unsigned long kiss_radio::nowMillis() {
  if (g_clock) return g_clock();
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (unsigned long)ts.tv_sec * 1000UL + ts.tv_nsec / 1000000UL;
}

void kiss_radio::setClockForTest(unsigned long (*fn)()) { g_clock = fn; }

static bool hasPassed(unsigned long deadline) {
  return (long)(nowMillis() - deadline) >= 0;
}

#define KLOG(fmt, ...) do { printf("KissModem: " fmt "\n", ##__VA_ARGS__); fflush(stdout); } while (0)

// ---------------------------------------------------------------- framing

bool kiss_radio::FrameParser::feed(uint8_t b) {
  if (_done) { _len = 0; _done = false; }   // the previous frame has been consumed
  if (b == FEND) {
    bool have = _active && _len > 0 && !_overflow;
    _active = true;          // a FEND both ends this frame and starts the next
    _escaped = false;
    _overflow = false;
    if (have) { _done = true; return true; }   // frame()/frameLen() stay valid until the next feed()
    _len = 0;
    return false;
  }
  if (!_active) return false;
  if (b == FESC) { _escaped = true; return false; }
  if (_escaped) {
    _escaped = false;
    if (b == TFEND) b = FEND;
    else if (b == TFESC) b = FESC;
    else return false;       // protocol violation: drop the byte, like the firmware
  }
  if (_len < MAX_FRAME) _buf[_len++] = b;
  else _overflow = true;     // too long: discard this frame
  return false;
}

static void putEscaped(std::vector<uint8_t>& out, uint8_t b) {
  if (b == FEND) { out.push_back(FESC); out.push_back(TFEND); }
  else if (b == FESC) { out.push_back(FESC); out.push_back(TFESC); }
  else out.push_back(b);
}

void kiss_radio::encodeFrame(std::vector<uint8_t>& out, uint8_t type, const uint8_t* data, int len) {
  out.push_back(FEND);
  putEscaped(out, type);
  for (int i = 0; i < len; i++) putEscaped(out, data[i]);
  out.push_back(FEND);
}

// ---------------------------------------------------------------- radio

KissModemRadio::KissModemRadio() {
  _baud = 115200;
  _max_power = 16;
  _freq = 869.618f; _bw = 62.5f; _sf = 8; _cr = 5;   // only used for airtime estimates until setParams()
  _tx_power = 0;
  _have_params = _have_power = false;
  _fd = -1;
  _ready = false;
  _next_open_at = 0;
  _backoff_ms = OPEN_BACKOFF_MIN_MS;
  _cfg_sent_at = _last_rx_at = _connected_at = 0;
  _cfg_ok_pending = 0;
  _cfg_sig_pending = false;
  _cfg_attempts = 0;
  _logged_open_fail = false;
  _rx_head = _rx_count = 0;
  _pend_valid = false;
  _pend_at = 0;
  _signal_report = false;
  _last_snr = _last_rssi = 0;
  _tx_await = _tx_done = _tx_ok = false;
  _tx_deadline = 0;
  _fw_busy = false;
  _fw_busy_until = 0;
  _chan_busy = false;
  _chan_poll_out = false;
  _next_chan_poll = _chan_poll_sent_at = 0;
  _noise_floor = 0;
  _next_slow_poll = 0;
  _fw_errors = _fw_errors_base = 0;
  _n_recv = _n_sent = 0;
}

KissModemRadio::~KissModemRadio() {
  close();
}

void KissModemRadio::setDevice(const char* path, int baud) {
  _path = path ? path : "";
  _baud = baud;
}

void KissModemRadio::begin() {
  if (_fd < 0 && !_path.empty()) tryOpen();
}

void KissModemRadio::close() {
  if (_fd >= 0) {
    ::close(_fd);
    _fd = -1;
  }
  _ready = false;
}

static speed_t baudConst(int baud) {
  switch (baud) {
    case 9600: return B9600;
    case 19200: return B19200;
    case 38400: return B38400;
    case 57600: return B57600;
    case 230400: return B230400;
    case 460800: return B460800;
    case 921600: return B921600;
    default: return B115200;
  }
}

void KissModemRadio::tryOpen() {
  unsigned long now = nowMillis();
  _next_open_at = now + _backoff_ms;

  int fd = ::open(_path.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) {
    if (!_logged_open_fail) {
      KLOG("cannot open %s: %s (will keep retrying)", _path.c_str(), strerror(errno));
      _logged_open_fail = true;
    }
    if (_backoff_ms < OPEN_BACKOFF_MAX_MS) _backoff_ms *= 2;
    return;
  }
  if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
    KLOG("%s is in use by another process", _path.c_str());
    ::close(fd);
    if (_backoff_ms < OPEN_BACKOFF_MAX_MS) _backoff_ms *= 2;
    return;
  }

  struct termios tio;
  if (tcgetattr(fd, &tio) == 0) {
    cfmakeraw(&tio);
    tio.c_cflag |= CLOCAL | CREAD;
    tio.c_cflag &= ~CRTSCTS;
    tio.c_cc[VMIN] = 0;
    tio.c_cc[VTIME] = 0;
    cfsetispeed(&tio, baudConst(_baud));
    cfsetospeed(&tio, baudConst(_baud));
    tcsetattr(fd, TCSANOW, &tio);
    tcflush(fd, TCIOFLUSH);
  }   // else: not a tty (test harness, socket): use it as is

  _fd = fd;
  _logged_open_fail = false;
  _ready = false;
  _parser.reset();
  _out.clear();
  _pend_valid = false;
  _fw_busy = false;
  _chan_busy = false;
  _chan_poll_out = false;
  _signal_report = false;
  _cfg_attempts = 0;
  _connected_at = _last_rx_at = now;
  KLOG("opened %s", _path.c_str());

  _out.push_back(FEND);   // terminates any half-received frame in the modem's parser
  sendConfig();
  flushOut();
}

void KissModemRadio::disconnect(const char* why) {
  if (_fd >= 0) {
    ::close(_fd);
    _fd = -1;
  }
  KLOG("disconnected (%s); will reopen %s", why, _path.c_str());
  flushPending();
  _ready = false;
  _out.clear();
  _parser.reset();
  _chan_busy = false;
  _chan_poll_out = false;
  _fw_busy = false;
  if (_tx_await && !_tx_done) {   // the packet is lost; let the mesh move on
    _tx_done = true;
    _tx_ok = false;
  }
  _next_open_at = nowMillis() + _backoff_ms;
  if (_backoff_ms < OPEN_BACKOFF_MAX_MS) _backoff_ms *= 2;
}

// ---------------------------------------------------------------- output

void KissModemRadio::queueHw(uint8_t sub, const uint8_t* data, int len) {
  if (_fd < 0) return;
  uint8_t buf[16];
  if (len > (int)sizeof(buf) - 1) return;
  buf[0] = sub;
  if (len > 0) memcpy(buf + 1, data, len);
  encodeFrame(_out, CMD_SETHARDWARE, buf, len + 1);
}

void KissModemRadio::queueCmd(uint8_t cmd, uint8_t value) {
  if (_fd < 0) return;
  encodeFrame(_out, cmd, &value, 1);
}

bool KissModemRadio::flushOut() {
  while (_fd >= 0 && !_out.empty()) {
    ssize_t n = ::write(_fd, _out.data(), _out.size());
    if (n > 0) {
      _out.erase(_out.begin(), _out.begin() + n);
      continue;
    }
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) break;
    disconnect("write failed");
    return false;
  }
  if (_fd >= 0 && _out.size() > OUT_MAX_BYTES) {
    disconnect("modem not accepting data");
    return false;
  }
  return true;
}

// Whole-MHz float to a Hz value without float noise: round to 100 Hz.
static uint32_t freqHz(float mhz) { return (uint32_t)llround((double)mhz * 1e4) * 100u; }
static uint32_t bwHz(float khz) { return (uint32_t)llround((double)khz * 1000.0); }

static void put32(uint8_t* p, uint32_t v) {
  p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; p[2] = (v >> 16) & 0xFF; p[3] = (v >> 24) & 0xFF;
}
static uint32_t get32(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void KissModemRadio::applyRadio() {
  if (_fd < 0 || !_have_params) return;
  uint8_t d[10];
  put32(d, freqHz(_freq));
  put32(d + 4, bwHz(_bw));
  d[8] = _sf;
  d[9] = _cr;
  queueHw(HW_SET_RADIO, d, 10);
  if (!_ready) _cfg_ok_pending++;
}

void KissModemRadio::applyPower() {
  if (_fd < 0 || !_have_power) return;
  _tx_power = clampPower(_tx_power);   // in case the limit was lowered after the value was set
  uint8_t p = (uint8_t)(int8_t)_tx_power;
  queueHw(HW_SET_TX_POWER, &p, 1);
  if (!_ready) _cfg_ok_pending++;
}

void KissModemRadio::sendConfig() {
  _cfg_sent_at = nowMillis();
  _cfg_ok_pending = 0;
  _cfg_sig_pending = true;
  uint8_t on = 1;
  queueHw(HW_SET_SIGNAL_REPORT, &on, 1);   // we need RxMeta for SNR/RSSI
  queueCmd(CMD_TXDELAY, CSMA_TXDELAY);
  queueCmd(CMD_PERSISTENCE, CSMA_PERSISTENCE);
  queueCmd(CMD_SLOTTIME, CSMA_SLOTTIME);
  queueCmd(CMD_TXTAIL, CSMA_TXTAIL);
  queueCmd(CMD_FULLDUPLEX, CSMA_FULLDUPLEX);
  applyRadio();
  applyPower();
}

int KissModemRadio::clampPower(int dbm) {
  int p = dbm;
  if (p > _max_power) p = _max_power;
  if (p < -9) p = -9;   // SX1262 lower limit
  if (p != dbm) {
    KLOG("tx power %d dBm clamped to %d (radio_modem_max_power=%d; the modem's amplifier adds about 8 dB)",
        dbm, p, _max_power);
  }
  return p;
}

void KissModemRadio::setParams(float freq, float bw, uint8_t sf, uint8_t cr) {
  _freq = freq; _bw = bw; _sf = sf; _cr = cr;
  _have_params = true;
  applyRadio();
  flushOut();
}

void KissModemRadio::setTxPower(int8_t dbm) {
  _tx_power = clampPower(dbm);
  _have_power = true;
  applyPower();
  flushOut();
}

// ---------------------------------------------------------------- input

void KissModemRadio::readSerial() {
  uint8_t buf[512];
  for (int round = 0; round < 8 && _fd >= 0; round++) {
    // a vanished device shows up as POLLHUP/POLLERR (and not always as a read error)
    struct pollfd pfd = { _fd, POLLIN, 0 };
    bool gone = ::poll(&pfd, 1, 0) > 0 && (pfd.revents & (POLLHUP | POLLERR | POLLNVAL));
    ssize_t n = ::read(_fd, buf, sizeof(buf));
    if (n < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return;
      disconnect("read failed");   // EIO/ENODEV: unplugged
      return;
    }
    if (n == 0) {         // nothing waiting (a tty read() with VMIN=0), unless the device hung up
      if (gone) disconnect("device went away");
      return;
    }
    _last_rx_at = nowMillis();
    for (ssize_t i = 0; i < n; i++) {
      if (_parser.feed(buf[i])) handleFrame(_parser.frame(), _parser.frameLen());
    }
    if (n < (ssize_t)sizeof(buf)) return;
  }
}

void KissModemRadio::pushRx(const Pkt& p) {
  if (_rx_count >= RX_QUEUE) {
    KLOG("receive queue full, packet dropped");
    return;
  }
  _rxq[(_rx_head + _rx_count) % RX_QUEUE] = p;
  _rx_count++;
}

void KissModemRadio::flushPending() {
  if (!_pend_valid) return;
  _pend_valid = false;
  _pend.has_meta = false;
  _pend.snr = 0;
  _pend.rssi = 0;
  pushRx(_pend);
}

void KissModemRadio::handleFrame(const uint8_t* f, int n) {
  if (n < 1) return;
  uint8_t port = f[0] >> 4, cmd = f[0] & 0x0F;
  if (port != 0) return;
  if (cmd == CMD_DATA) {
    handleData(f + 1, n - 1);
  } else if (cmd == CMD_SETHARDWARE && n >= 2) {
    if (f[1] != RESP_RX_META) flushPending();   // anything but its RxMeta ends the wait
    handleHw(f[1], f + 2, n - 2);
  }
}

void KissModemRadio::handleData(const uint8_t* d, int n) {
  flushPending();
  if (n <= 0 || n > MAX_PKT) return;
  Pkt p;
  p.len = (uint8_t)n;
  p.has_meta = false;
  p.snr = p.rssi = 0;
  memcpy(p.data, d, n);
  if (_signal_report) {
    _pend = p;
    _pend_valid = true;
    _pend_at = nowMillis();
  } else {
    pushRx(p);
  }
}

void KissModemRadio::handleHw(uint8_t sub, const uint8_t* d, int n) {
  switch (sub) {
    case RESP_RX_META:
      if (_pend_valid && n >= 2) {
        _pend.has_meta = true;
        _pend.snr = (int8_t)d[0] / 4.0f;     // the firmware sends SNR * 4
        _pend.rssi = (float)(int8_t)d[1];
        _pend_valid = false;
        pushRx(_pend);
      }
      break;

    case RESP_OK:
      if (!_ready && _cfg_ok_pending > 0) _cfg_ok_pending--;
      break;

    case RESP_SIGNAL_REPORT:
      _signal_report = n >= 1 && d[0] != 0;
      _cfg_sig_pending = false;
      if (!_signal_report) KLOG("modem has signal reporting off; RSSI/SNR will be missing");
      break;

    case RESP_ERROR: {
      uint8_t code = n >= 1 ? d[0] : 0;
      if (code == ERR_TX_BUSY) {
        if (_tx_await && !_tx_done) {   // the data frame was refused: a packet is already pending in the modem
          KLOG("modem refused the packet (TxBusy)");
          _tx_done = true;
          _tx_ok = false;
          // _fw_busy stays set: the modem will still send a TxDone for what it holds
        } else {
          KLOG("modem reports TxBusy with no transmit pending (output queue full?)");
        }
      } else if (!_ready && code == 0x05 && _cfg_sig_pending) {   // UnknownCmd: old firmware without signal report
        _cfg_sig_pending = false;
        KLOG("modem firmware has no signal report; RSSI/SNR will be missing");
      } else {
        KLOG("modem error 0x%02X", code);
      }
      break;
    }

    case RESP_TX_DONE: {
      bool ok = n >= 1 && d[0] != 0;
      _fw_busy = false;
      if (ok) _n_sent++;
      if (_tx_await && !_tx_done) {
        _tx_done = true;
        _tx_ok = ok;
        if (!ok) KLOG("modem reports transmit failed");
      }
      break;
    }

    case RESP_CHANNEL_BUSY:
      _chan_poll_out = false;
      if (n >= 1) _chan_busy = d[0] != 0;
      break;

    case RESP_NOISE_FLOOR:
      if (n >= 2) _noise_floor = (int16_t)((uint16_t)d[0] | ((uint16_t)d[1] << 8));
      break;

    case RESP_STATS:
      if (n >= 12) _fw_errors = get32(d + 8);
      break;

    case RESP_RADIO:
      if (_ready && _have_params && n >= 10) {
        if (get32(d) != freqHz(_freq) || get32(d + 4) != bwHz(_bw) || d[8] != _sf || d[9] != _cr) {
          KLOG("modem radio settings differ from ours (it was reset?); re-applying");
          applyRadio();
        }
      }
      break;

    case RESP_TX_POWER:
      if (_ready && _have_power && n >= 1 && (int8_t)d[0] != _tx_power) {
        KLOG("modem tx power %d differs from ours %d; re-applying", (int)(int8_t)d[0], _tx_power);
        applyPower();
      }
      break;

    default:
      break;
  }
}

// ---------------------------------------------------------------- loop

uint32_t KissModemRadio::txTimeoutMs(int len) {
  // the modem may wait for a clear channel (up to 1.5x a max-size packet) before it transmits
  return getEstAirtimeFor(len) * 3 / 2 + getEstAirtimeFor(MAX_PKT) * 3 / 2 + 1000;
}

void KissModemRadio::loop() {
  unsigned long now = nowMillis();

  if (_tx_await && !_tx_done && hasPassed(_tx_deadline)) {
    KLOG("no TxDone from the modem, giving up on this packet");
    _tx_done = true;
    _tx_ok = false;
  }

  if (_fd < 0) {
    if (!_path.empty() && hasPassed(_next_open_at)) tryOpen();
    if (_fd < 0) return;
  }

  readSerial();
  if (_fd < 0) return;
  // tryOpen() and readSerial() stamp times with the clock as it is then; an older 'now' would make
  // the unsigned age arithmetic below wrap and look like a timeout.
  now = nowMillis();

  if (_pend_valid && now - _pend_at >= META_WAIT_MS) flushPending();

  if (!_ready) {
    if (!_have_params || !_have_power) {
      // Never transmit on the modem's own defaults: its firmware may be set to full power (1 W).
      _cfg_sent_at = now;   // nothing to acknowledge yet; setParams()/setTxPower() send theirs when called
    } else if (_cfg_ok_pending <= 0 && !_cfg_sig_pending) {
      _ready = true;
      _backoff_ms = OPEN_BACKOFF_MIN_MS;
      _next_chan_poll = now;
      _next_slow_poll = now;
      KLOG("modem ready (tx power %d dBm)", _tx_power);
    } else if (now - _cfg_sent_at >= CONFIG_TIMEOUT_MS) {
      if (++_cfg_attempts >= CONFIG_MAX_ATTEMPTS) {
        disconnect("modem did not accept its configuration");
        return;
      }
      KLOG("no acknowledgement of the configuration, resending");
      sendConfig();
    }
  }

  if (_ready) {
    if (now - _last_rx_at > LIVENESS_TIMEOUT_MS) {
      disconnect("modem went silent");
      return;
    }
    if (hasPassed(_next_chan_poll) && (!_chan_poll_out || now - _chan_poll_sent_at >= 1000)) {
      queueHw(HW_IS_CHANNEL_BUSY, NULL, 0);
      _chan_poll_out = true;
      _chan_poll_sent_at = now;
      _next_chan_poll = now + CHAN_POLL_MS;
    }
    if (hasPassed(_next_slow_poll)) {
      queueHw(HW_GET_NOISE_FLOOR, NULL, 0);
      queueHw(HW_GET_STATS, NULL, 0);
      queueHw(HW_GET_RADIO, NULL, 0);
      queueHw(HW_GET_TX_POWER, NULL, 0);
      _next_slow_poll = now + SLOW_POLL_MS;
    }
  }

  flushOut();
}

int KissModemRadio::recvRaw(uint8_t* bytes, int sz) {
  if (_rx_count == 0) return 0;
  Pkt& p = _rxq[_rx_head];
  int len = p.len;
  if (len > sz) len = sz;
  memcpy(bytes, p.data, len);
  _last_snr = p.snr;
  _last_rssi = p.rssi;
  _rx_head = (_rx_head + 1) % RX_QUEUE;
  _rx_count--;
  if (len > 0) _n_recv++;
  return len;
}

// Same arithmetic as RadioLib's SX126x getTimeOnAir (explicit header, CRC on), with the
// firmware's preamble length (RadioLibWrapper::preambleLengthForSF).
uint32_t KissModemRadio::getEstAirtimeFor(int len_bytes) {
  if (len_bytes < 0) len_bytes = 0;
  if (len_bytes > MAX_PKT) len_bytes = MAX_PKT;
  int sf = _sf < 5 ? 5 : (_sf > 12 ? 12 : _sf);
  double bw_hz = (double)_bw * 1000.0;
  if (bw_hz < 1000.0) bw_hz = 1000.0;
  uint32_t tsym_us = (uint32_t)(((uint64_t)1 << sf) * 1000000.0 / bw_hz);

  uint32_t sfCoeff1_x4 = (sf == 5 || sf == 6) ? 25 : 17;
  uint32_t sfCoeff2 = (sf == 5 || sf == 6) ? 0 : 8;
  uint32_t sfDivisor = 4 * sf;
  if (tsym_us >= 16000) sfDivisor = 4 * (sf - 2);

  int32_t numerator = 8 * len_bytes + 16 /*CRC*/ - 4 * sf + (int32_t)sfCoeff2 + 20 /*explicit header*/;
  if (numerator < 0) numerator = 0;
  uint32_t cr = _cr < 5 ? 5 : (_cr > 8 ? 8 : _cr);
  if (cr == 7) cr = 8;   // RadioLib treats 4/7 as 4/8 here
  uint32_t payload_syms = (((uint32_t)numerator + sfDivisor - 1) / sfDivisor) * cr;
  uint32_t preamble = sf <= 8 ? 32 : 16;
  uint32_t total_x4 = (preamble + 8) * 4 + sfCoeff1_x4 + payload_syms * 4;
  uint64_t us = (uint64_t)tsym_us * total_x4 / 4;
  return (uint32_t)(us / 1000);
}

// Same scoring as RadioLibWrapper::packetScoreInt(), using the current SF.
float KissModemRadio::packetScore(float snr, int packet_len) {
  static const float snr_threshold[] = { -7.5f, -10.0f, -12.5f, -15.0f, -17.5f, -20.0f };   // SF7..SF12
  int sf = _sf;
  if (sf < 7 || sf > 12) return 0.0f;
  if (snr < snr_threshold[sf - 7]) return 0.0f;
  float success_rate = (snr - snr_threshold[sf - 7]) / 10.0f;
  float collision_penalty = 1.0f - (packet_len / 256.0f);
  float score = success_rate * collision_penalty;
  return score < 0.0f ? 0.0f : (score > 1.0f ? 1.0f : score);
}

bool KissModemRadio::startSendRaw(const uint8_t* bytes, int len) {
  if (!_ready || _fd < 0 || len <= 0 || len > MAX_PKT) return false;
  if (_tx_await) return false;
  if (_fw_busy && !hasPassed(_fw_busy_until)) return false;   // an earlier packet may still be in the modem

  encodeFrame(_out, CMD_DATA, bytes, len);
  _tx_await = true;
  _tx_done = _tx_ok = false;
  _tx_deadline = nowMillis() + txTimeoutMs(len);
  _fw_busy = true;
  _fw_busy_until = _tx_deadline;
  flushOut();
  return _fd >= 0;
}

void KissModemRadio::onSendFinished() {
  _tx_await = false;
  _tx_done = false;
}

bool KissModemRadio::isReceiving() {
  // not ready counts as busy so the mesh holds its transmissions while the modem is away
  if (!_ready) return true;
  if (_tx_await || (_fw_busy && !hasPassed(_fw_busy_until))) return true;
  return _chan_busy;
}

uint32_t KissModemRadio::getRngSeed() {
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
