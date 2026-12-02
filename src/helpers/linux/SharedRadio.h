#pragma once

// Sharing one LoRa radio between two MeshCore processes on Linux.
//
// The process that owns the hardware (the repeater daemon) wraps its radio
// driver in a SharedRadioHub and hands the hub to its Mesh. A second process
// (the companion daemon) uses a SharedRadioClient as its radio. The two talk
// over a Unix SOCK_SEQPACKET socket.
//
// What each node sees:
//  - Every packet the real radio receives is delivered to both nodes.
//  - A packet either node transmits goes on air once, and is also delivered to
//    the other node as if it had been heard on air. A radio cannot hear its own
//    transmissions, so without this the colocated repeater would never repeat
//    the companion (and the companion would never hear its own repeater).
//  - Transmissions are serialised: the hub only starts a client transmission
//    when the host is not sending, and reports the channel busy to the host
//    while a client transmission is on air.
//
// Radio settings (frequency, bandwidth, SF, CR, TX power) belong to the host.
// The client is told what they are and cannot change them.
//
// Depends only on mesh::Radio and POSIX sockets, so it is host-unit-tested
// (test/test_shared_radio).

#if defined(ARDULINUX_PLATFORM) || defined(LINUX_PLATFORM) || defined(MESHCORE_HOST_TEST)

#include <Dispatcher.h>
#include <stdint.h>
#include <string>

namespace shared_radio {

const uint8_t PROTOCOL_VER = 1;
const int MAX_PKT = 255;

// first byte of every message
enum : uint8_t {
  MSG_PARAMS  = 'P',   // hub -> client: Params
  MSG_RX      = 'R',   // hub -> client: RxHeader + raw packet
  MSG_TX_DONE = 'D',   // hub -> client: seq, ok
  MSG_STATE   = 'S',   // hub -> client: State
  MSG_TX      = 'T',   // client -> hub: seq + raw packet
};

// Both ends are built from the same tree and run on the same machine, so the
// structs go over the socket as-is. PROTOCOL_VER guards against a stale binary.
struct Params {
  uint8_t  type;
  uint8_t  ver;
  uint8_t  sf, cr;
  int8_t   tx_power;
  uint8_t  reserved[3];
  float    freq, bw;
  uint32_t airtime_ms[MAX_PKT + 1];   // estimated airtime for each packet length
};

struct RxHeader {
  uint8_t type;
  uint8_t loopback;   // 1 = transmitted by the host node, not heard on air
  int16_t rssi;
  float   snr;
};

struct State {
  uint8_t type;
  uint8_t busy;       // channel busy, or the radio is transmitting
  int16_t noise_floor;
};

// signal figures reported for a packet that came from the colocated node
const float LOOPBACK_SNR  = 12.0f;
const float LOOPBACK_RSSI = -30.0f;

unsigned long nowMillis();

struct Pkt {
  uint8_t len;
  uint8_t seq;
  uint8_t loopback;
  float   snr, rssi;
  uint8_t data[MAX_PKT];
};

// small fixed ring buffer of packets
template <int N> class PktQueue {
  Pkt _items[N];
  int _head = 0, _count = 0;
public:
  bool empty() const { return _count == 0; }
  bool full() const { return _count == N; }
  void clear() { _head = _count = 0; }
  Pkt* push() {   // returns the slot to fill, or NULL if full
    if (_count == N) return NULL;
    Pkt* p = &_items[(_head + _count) % N];
    _count++;
    return p;
  }
  Pkt* front() { return _count ? &_items[_head] : NULL; }
  void pop() { if (_count) { _head = (_head + 1) % N; _count--; } }
};

}  // namespace shared_radio

class SharedRadioHub : public mesh::Radio {
  mesh::Radio* _inner;
  int _listen_fd, _client_fd;
  std::string _path;

  // what the host node last told us about the radio configuration
  float _freq, _bw;
  uint8_t _sf, _cr;
  int8_t _tx_power;
  bool _params_dirty;
  unsigned long _next_params_at;

  // host transmit in progress (between startSendRaw() and onSendFinished())
  bool _host_tx;
  bool _host_tx_done;   // the radio said that send went out (a send that timed out is not passed to the client)
  shared_radio::Pkt _host_tx_pkt;

  // client transmit
  shared_radio::PktQueue<4> _client_txq;
  bool _client_tx_active;
  shared_radio::Pkt _client_tx_pkt;
  unsigned long _client_tx_deadline;
  unsigned long _client_wait_start;   // 0 = not waiting for a clear channel

  // client packets waiting to be handed to the host node's recvRaw()
  shared_radio::PktQueue<8> _to_host;
  bool _last_rx_loopback;

  // fingerprints of the packets most recently handed over from the client (see cameFromClient)
  struct FromClient { uint64_t print; unsigned long at; };
  FromClient _from_client[16];
  int _from_client_next;
  void noteFromClient(const uint8_t* raw, int len);

  bool _last_busy, _channel_busy;
  unsigned long _next_state_check, _next_state_force;

  void acceptClient();
  void dropClient();
  void readClient();
  void serviceClientTx();
  void publishState();
  void sendParams();
  bool sendMsg(const void* msg, size_t len);
  void sendRx(const uint8_t* bytes, int len, float snr, float rssi, bool loopback);
  void sendTxDone(uint8_t seq, bool ok);

public:
  SharedRadioHub(mesh::Radio& inner);
  ~SharedRadioHub();

  // Start listening on a Unix socket. NULL or empty path leaves sharing off, in
  // which case the hub is a plain pass-through to the wrapped radio.
  bool listen(const char* path);
  void close();
  const char* path() const { return _path.c_str(); }
  bool hasClient() const { return _client_fd >= 0; }

  // Did the client (the co-hosted node) transmit this packet in the last half minute? Told from the
  // packet's type and payload, which stay the same however many times it is relayed, so the host
  // can ask at any point while it handles the packet. Lets the host decline to repeat it: both
  // nodes use the same antenna, so a repeat reaches nobody the original did not.
  bool cameFromClient(uint8_t payload_type, const uint8_t* payload, int len) const;

  // The host node calls this (cheaply, any time) with its current settings.
  void setReportedParams(float freq, float bw, uint8_t sf, uint8_t cr, int8_t tx_power);

  // mesh::Radio
  void begin() override { _inner->begin(); }
  int recvRaw(uint8_t* bytes, int sz) override;
  uint32_t getEstAirtimeFor(int len_bytes) override { return _inner->getEstAirtimeFor(len_bytes); }
  float packetScore(float snr, int packet_len) override { return _inner->packetScore(snr, packet_len); }
  bool startSendRaw(const uint8_t* bytes, int len) override;
  bool isSendComplete() override {
    bool done = _inner->isSendComplete();
    if (done && _host_tx) _host_tx_done = true;
    return done;
  }
  void onSendFinished() override;
  void loop() override;
  int getNoiseFloor() const override { return _inner->getNoiseFloor(); }
  void triggerNoiseFloorCalibrate(int threshold) override { _inner->triggerNoiseFloorCalibrate(threshold); }
  void setCADEnabled(bool enable) override { _inner->setCADEnabled(enable); }
  void resetAGC() override { if (!_client_tx_active) _inner->resetAGC(); }
  bool isInRecvMode() const override { return _inner->isInRecvMode(); }
  bool isReceiving() override { return _client_tx_active || _inner->isReceiving(); }
  float getLastRSSI() const override;
  float getLastSNR() const override;
};

class SharedRadioClient : public mesh::Radio {
  int _fd;
  std::string _path;
  unsigned long _next_connect_at;

  bool _have_params;
  shared_radio::Params _params;
  bool _busy;
  int16_t _noise_floor;

  shared_radio::PktQueue<16> _rxq;
  float _last_snr, _last_rssi;
  bool _last_loopback;

  bool _tx_pending, _tx_done;
  uint8_t _tx_seq;
  uint32_t _n_recv, _n_sent;

  void tryConnect();
  void disconnect();
  void readHub();

public:
  SharedRadioClient();
  ~SharedRadioClient();

  // Remember the hub's socket path and try to connect. A failed attempt is not
  // fatal: loop() keeps retrying, so the two daemons can start in either order.
  bool connectTo(const char* path);
  bool isConnected() const { return _fd >= 0; }

  // Radio settings as reported by the hub. False until the first report arrives.
  bool getHubParams(float& freq, float& bw, uint8_t& sf, uint8_t& cr, int8_t& tx_power) const;

  // mesh::Radio
  int recvRaw(uint8_t* bytes, int sz) override;
  uint32_t getEstAirtimeFor(int len_bytes) override;
  float packetScore(float snr, int packet_len) override;
  bool startSendRaw(const uint8_t* bytes, int len) override;
  bool isSendComplete() override { return _tx_done; }
  void onSendFinished() override { _tx_pending = _tx_done = false; }
  void loop() override;
  int getNoiseFloor() const override { return _noise_floor; }
  bool isInRecvMode() const override { return !_tx_pending; }
  bool isReceiving() override { return _fd < 0 || _busy; }   // hold transmissions while the hub is away
  float getLastRSSI() const override { return _last_rssi; }
  float getLastSNR() const override { return _last_snr; }

  // True when the packet last returned by recvRaw() was transmitted by the node that owns the
  // radio (handed over by the hub) rather than heard on air.
  bool lastRxWasLoopback() const { return _last_loopback; }

  // The parts of the RadioLibWrapper surface the companion firmware calls on
  // its radio driver. Settings are owned by the hub, so the setters do nothing.
  void setParams(float freq, float bw, uint8_t sf, uint8_t cr) { }
  void setTxPower(int8_t dbm) { }
  bool setRxBoostedGainMode(bool en) { return false; }
  bool getRxBoostedGainMode() const { return false; }
  uint32_t getPacketsRecv() const { return _n_recv; }
  uint32_t getPacketsSent() const { return _n_sent; }
  uint32_t getPacketsRecvErrors() const { return 0; }
  void resetStats() { _n_recv = _n_sent = 0; }
  uint32_t getRngSeed();
};

#endif
