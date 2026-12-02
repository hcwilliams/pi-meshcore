#pragma once

// A mesh::Radio that drives a MeshCore KISS USB/serial modem (examples/kiss_modem,
// docs/kiss_modem_protocol.md) from Linux, so the repeater daemon can use a LoRa
// board on a USB port instead of an SPI SX1262.
//
// Everything is non-blocking and driven from loop(). The class survives the modem
// being unplugged: it reopens the device with backoff, re-applies the radio
// parameters and TX power after every (re)connect, and reports the channel as
// busy (isReceiving() == true) until the modem is configured, so the mesh holds
// its transmissions meanwhile.
//
// What the firmware does that this class relies on (see the .cpp for details):
//  - it emits a data frame, then (if signal reporting is on) an RxMeta frame with
//    SNR*4 and RSSI; the pair is matched here;
//  - after a data frame it sends TxDone (0xF8) when the radio has finished;
//  - it runs its own p-persistent CSMA before transmitting, configured at connect
//    to "transmit as soon as the channel is clear" (the mesh Dispatcher already
//    backs off on a busy channel).
//
// Depends only on mesh::Radio and POSIX (termios), so it is host-unit-tested
// (test/test_kiss_radio).

#if defined(ARDULINUX_PLATFORM) || defined(LINUX_PLATFORM) || defined(MESHCORE_HOST_TEST)

#include <Dispatcher.h>
#include <stdint.h>
#include <string>
#include <vector>

namespace kiss_radio {

const int MAX_PKT = 255;            // MeshCore MAX_TRANS_UNIT
const int MAX_FRAME = 512;          // firmware KISS_MAX_FRAME_SIZE
const int RX_QUEUE = 16;

const uint8_t FEND = 0xC0, FESC = 0xDB, TFEND = 0xDC, TFESC = 0xDD;

// KISS commands (low nibble of the type byte)
const uint8_t CMD_DATA = 0x00, CMD_TXDELAY = 0x01, CMD_PERSISTENCE = 0x02, CMD_SLOTTIME = 0x03,
              CMD_TXTAIL = 0x04, CMD_FULLDUPLEX = 0x05, CMD_SETHARDWARE = 0x06;

// SetHardware sub-commands (requests)
const uint8_t HW_SET_RADIO = 0x09, HW_SET_TX_POWER = 0x0A, HW_GET_RADIO = 0x0B, HW_GET_TX_POWER = 0x0C,
              HW_IS_CHANNEL_BUSY = 0x0E, HW_GET_NOISE_FLOOR = 0x10, HW_GET_STATS = 0x12,
              HW_SET_SIGNAL_REPORT = 0x19;

// responses / unsolicited
const uint8_t RESP_RADIO = 0x8B, RESP_TX_POWER = 0x8C, RESP_CHANNEL_BUSY = 0x8E, RESP_NOISE_FLOOR = 0x90,
              RESP_STATS = 0x92, RESP_SIGNAL_REPORT = 0x9A, RESP_OK = 0xF0, RESP_ERROR = 0xF1,
              RESP_TX_DONE = 0xF8, RESP_RX_META = 0xF9;

const uint8_t ERR_TX_BUSY = 0x07;

// CSMA settings sent to the modem at every connect (units of 10 ms where applicable)
const uint8_t CSMA_TXDELAY = 0;       // no key-up delay: LoRa needs none (firmware default is 500 ms)
const uint8_t CSMA_PERSISTENCE = 255; // always transmit as soon as the channel is clear (default 63 adds ~300 ms)
const uint8_t CSMA_SLOTTIME = 1;      // 10 ms re-check slot (default 100 ms)
const uint8_t CSMA_TXTAIL = 0;
const uint8_t CSMA_FULLDUPLEX = 0;    // keep the firmware's last-instant carrier check

struct Pkt {
  uint8_t len;
  bool has_meta;
  float snr, rssi;
  uint8_t data[MAX_PKT];
};

unsigned long nowMillis();

// Test hook: replace the millisecond clock (NULL restores the real one).
void setClockForTest(unsigned long (*fn)());

// KISS stream decoder: feed bytes, get whole unescaped frames (type byte first).
class FrameParser {
  uint8_t _buf[MAX_FRAME + 4];
  int _len;
  bool _active, _escaped, _overflow, _done;
public:
  FrameParser() { reset(); }
  void reset() { _len = 0; _active = _escaped = _overflow = _done = false; }
  // returns true when a complete non-empty frame is available in frame()/frameLen()
  bool feed(uint8_t b);
  const uint8_t* frame() const { return _buf; }
  int frameLen() const { return _len; }
};

// append a KISS frame (FEND type data FEND, escaped) to out
void encodeFrame(std::vector<uint8_t>& out, uint8_t type, const uint8_t* data, int len);

}  // namespace kiss_radio

class KissModemRadio : public mesh::Radio {
  // configuration
  std::string _path;
  int _baud;
  int _max_power;

  // desired radio settings (what the modem must be running)
  float _freq, _bw;
  uint8_t _sf, _cr;
  int _tx_power;          // already clamped
  bool _have_params, _have_power;

  // link state
  int _fd;
  bool _ready;            // connected and configured
  unsigned long _next_open_at, _backoff_ms;
  unsigned long _cfg_sent_at, _last_rx_at, _connected_at;
  int _cfg_ok_pending, _cfg_attempts;
  bool _cfg_sig_pending;
  bool _logged_open_fail;
  kiss_radio::FrameParser _parser;
  std::vector<uint8_t> _out;

  // receive
  kiss_radio::Pkt _rxq[kiss_radio::RX_QUEUE];
  int _rx_head, _rx_count;
  kiss_radio::Pkt _pend;          // data frame waiting for its RxMeta
  bool _pend_valid;
  unsigned long _pend_at;
  bool _signal_report;            // modem confirmed RxMeta is enabled
  float _last_snr, _last_rssi;

  // transmit
  bool _tx_await;                 // startSendRaw() accepted, not yet finished
  bool _tx_done, _tx_ok;
  unsigned long _tx_deadline;
  bool _fw_busy;                  // the modem may still have a transmission in flight
  unsigned long _fw_busy_until;

  // polled state
  bool _chan_busy;
  bool _chan_poll_out;
  unsigned long _next_chan_poll, _chan_poll_sent_at;
  int _noise_floor;
  unsigned long _next_slow_poll;
  uint32_t _fw_errors, _fw_errors_base;

  // counters
  uint32_t _n_recv, _n_sent;

  void tryOpen();
  void disconnect(const char* why);
  void sendConfig();
  void applyRadio();
  void applyPower();
  void queueHw(uint8_t sub, const uint8_t* data, int len);
  void queueCmd(uint8_t cmd, uint8_t value);
  bool flushOut();
  void readSerial();
  void handleFrame(const uint8_t* f, int n);
  void handleData(const uint8_t* d, int n);
  void handleHw(uint8_t sub, const uint8_t* d, int n);
  void flushPending();
  void pushRx(const kiss_radio::Pkt& p);
  uint32_t txTimeoutMs(int len);
  int clampPower(int dbm);

public:
  KissModemRadio();
  ~KissModemRadio();

  // Which device to open (e.g. /dev/serial/by-id/usb-...). baud is nominal for USB CDC.
  void setDevice(const char* path, int baud = 115200);
  // Upper bound for every power value sent to the modem. The modem board's amplifier adds
  // about 8 dB to the SX1262 setting, so this is a regulatory limit; clamps are logged.
  void setMaxPower(int dbm) { _max_power = dbm; }
  int maxPower() const { return _max_power; }
  int txPower() const { return _tx_power; }   // the (clamped) value in force

  bool isConnected() const { return _fd >= 0; }
  bool isReady() const { return _ready; }
  void close();

  // mesh::Radio
  void begin() override;
  void loop() override;
  int recvRaw(uint8_t* bytes, int sz) override;
  uint32_t getEstAirtimeFor(int len_bytes) override;
  float packetScore(float snr, int packet_len) override;
  bool startSendRaw(const uint8_t* bytes, int len) override;
  bool isSendComplete() override { return _tx_done; }
  void onSendFinished() override;
  int getNoiseFloor() const override { return _noise_floor; }
  bool isInRecvMode() const override { return _ready && !_tx_await; }
  bool isReceiving() override;
  float getLastRSSI() const override { return _last_rssi; }
  float getLastSNR() const override { return _last_snr; }
  // the firmware calibrates its own noise floor (every 2 s) and resets its AGC (every 30 s)
  void triggerNoiseFloorCalibrate(int threshold) override { }
  void setCADEnabled(bool enable) override { }
  void resetAGC() override { }

  // the RadioLibWrapper surface the repeater calls on its radio driver
  void setParams(float freq, float bw, uint8_t sf, uint8_t cr);
  void setTxPower(int8_t dbm);
  bool setRxBoostedGainMode(bool) { return false; }
  bool getRxBoostedGainMode() const { return false; }
  bool configSideDetectors(const uint8_t[], uint8_t, float) { return false; }
  uint8_t getSpreadingFactor() const { return _sf; }
  uint32_t getPacketsRecv() const { return _n_recv; }
  uint32_t getPacketsSent() const { return _n_sent; }
  uint32_t getPacketsRecvErrors() const { return _fw_errors - _fw_errors_base; }
  void resetStats() { _n_recv = _n_sent = 0; _fw_errors_base = _fw_errors; }
  uint32_t getRngSeed();
};

#endif
