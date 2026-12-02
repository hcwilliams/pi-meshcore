#pragma once

// The companion daemon's radio: the shared radio ("main", a SharedRadioClient talking to the
// repeater daemon's hub) plus, optionally, a second radio of its own ("yagi") that sits on a
// directional antenna.
//
//  - Listening: both radios, always (once the Yagi radio is up). A packet that arrives on both is
//    handed to the node once (see recvRaw()), after a short wait for the other radio's copy, so that
//    the node knows exactly which antenna(s) heard it (rxSource()).
//  - Sending: through the Yagi radio only while "Yagi mode" is on AND that radio is up and has been
//    given the hub's radio settings; otherwise through main, exactly as without a Yagi radio.
//  - The Yagi radio's frequency, bandwidth, SF and CR are never configured here: they follow what
//    the hub reports, and are applied again whenever that report changes.
//
// Depends only on mesh::Radio and std::function, so it is host-unit-tested (test/test_dual_radio)
// with two fake radios. The pieces that are specific to the real radios (the hub's settings, the
// loopback flag, setting the SX1262's parameters) come in through Hooks.

#if defined(ARDULINUX_PLATFORM) || defined(LINUX_PLATFORM) || defined(MESHCORE_HOST_TEST)

#include <Dispatcher.h>
#include <stdint.h>
#include <functional>
#include <string>

class DualRadio : public mesh::Radio {
public:
  struct Hooks {
    // Did the packet main's recvRaw() last returned come from the co-hosted repeater rather than the air?
    std::function<bool()> main_loopback;
    // Radio settings the hub reports. False until the first report.
    std::function<bool(float& freq, float& bw, uint8_t& sf, uint8_t& cr, int8_t& tx_power)> hub_params;
    // Give the Yagi radio those settings. True if it took them.
    std::function<bool(float freq, float bw, uint8_t sf, uint8_t cr)> yagi_set_params;
    std::function<bool()> main_connected;     // optional
    std::function<uint32_t()> rng_seed;       // optional
    std::function<unsigned long()> now;       // optional: milliseconds (tests drive it)
  };

  // A packet heard on both radios is one transmission: the second arrival within this time is dropped.
  static const unsigned long DUP_WINDOW_MS = 3000;
  // The repeater's radio hears this node's Yagi transmissions on air and the hub passes them back
  // on main; such a copy of a packet this node sent is dropped for this long after the send began.
  static const unsigned long ECHO_WINDOW_MS = 20000;
  // A packet that one radio heard is held back for the other radio's copy, so that the source can be stated
  // exactly. Measured on the live node: when both hear a packet the Yagi (SPI) copy comes first and main's
  // follows after 1..329 ms (median 53, p90 95). The other way round it would normally have come already.
  static const unsigned long PAIR_WAIT_MS = 400;   // heard on the Yagi first: wait this long for main's copy
  static const unsigned long MAIN_WAIT_MS = 60;     // heard on main first: wait this long for the Yagi's copy
  enum { HOLD_SLOTS = 8 };                         // packets held at once; the 9th makes the oldest go on early
  enum { POOL_SLOTS = 16 };                        // held plus complete ones not yet taken (one is taken per recvRaw call)
  // How long to wait before offering the Yagi radio its settings again after it refused them.
  static const unsigned long PARAMS_RETRY_MS = 5000;

  DualRadio(mesh::Radio& main, const Hooks& hooks);

  // ---- the Yagi radio. Without any of these calls the object is just a pass-through to main.
  void setYagiConfigured(bool configured) { _yagi_configured = configured; }
  // The Yagi radio came up (already begin()ed by the caller).
  void attachYagi(mesh::Radio* yagi);
  // It did not: remember why, run on main alone.
  void setYagiFailed(const char* why) { _yagi_error = why ? why : "failed"; _yagi = NULL; _params_ok = false; }
  bool yagiConfigured() const { return _yagi_configured; }
  bool yagiInitialised() const { return _yagi != NULL; }
  const char* yagiError() const { return _yagi_error.c_str(); }
  // Initialised and given the hub's current settings: a transmission may go out through it.
  bool yagiReady() const;
  // "Yagi mode": the user's wish. Only read when a send starts.
  void setYagiMode(bool on) { _yagi_mode = on; }
  bool yagiMode() const { return _yagi_mode; }
  // The next send would go through the Yagi radio.
  bool yagiActive() const { return _yagi_mode && yagiReady(); }

  // Which antenna(s) heard the packet last returned by recvRaw(). Values are the wire values used by
  // mesh::Packet::_rx_src: 0 vertical (main) only, 1 Yagi only, 2 both.
  enum RxSource : uint8_t { MAIN_ONLY = 0, YAGI_ONLY = 1, BOTH = 2 };
  struct RxInfo {
    RxSource src;
    float main_snr, main_rssi;   // valid unless src == YAGI_ONLY
    float yagi_snr, yagi_rssi;   // valid unless src == MAIN_ONLY
  };
  const RxInfo& rxInfo() const { return _last_info; }
  RxSource rxSource() const { return _last_info.src; }

  // Where the packet last returned by recvRaw() came from, and where the last send went.
  // (lastRxViaYagi: the Yagi radio heard it, alone or together with main.)
  bool lastRxViaYagi() const { return _last_info.src != MAIN_ONLY; }
  bool lastRxWasLoopback() const { return _last_rx_loop; }
  bool lastSendViaYagi() const { return _last_send_yagi; }

  // Packets that arrived on both radios (second copy dropped or merged), and the second copy's figures.
  uint32_t duplicatesDropped() const { return _dups; }
  uint32_t selfEchoesDropped() const { return _echoes; }
  uint32_t paramsApplied() const { return _params_applied; }
  bool lastDuplicate(bool& via_yagi, float& snr, float& rssi) const {
    via_yagi = _dup_yagi; snr = _dup_snr; rssi = _dup_rssi; return _dups > 0;
  }

  // ---- settings the shared radio's owner controls, as the companion firmware expects of radio_driver
  bool getHubParams(float& freq, float& bw, uint8_t& sf, uint8_t& cr, int8_t& tx_power) const {
    return _hooks.hub_params ? _hooks.hub_params(freq, bw, sf, cr, tx_power) : false;
  }
  bool isConnected() const { return _hooks.main_connected ? _hooks.main_connected() : true; }
  uint32_t getRngSeed() { return _hooks.rng_seed ? _hooks.rng_seed() : 0; }
  void setParams(float freq, float bw, uint8_t sf, uint8_t cr) { }
  void setTxPower(int8_t dbm) { }
  bool setRxBoostedGainMode(bool en) { return false; }
  bool getRxBoostedGainMode() const { return false; }
  uint32_t getPacketsRecv() const { return _n_recv; }
  uint32_t getPacketsSent() const { return _n_sent; }
  uint32_t getPacketsRecvErrors() const { return 0; }
  void resetStats() { _n_recv = _n_sent = 0; }

  // ---- mesh::Radio
  void begin() override;
  int recvRaw(uint8_t* bytes, int sz) override;
  uint32_t getEstAirtimeFor(int len_bytes) override { return _main.getEstAirtimeFor(len_bytes); }
  float packetScore(float snr, int packet_len) override { return _main.packetScore(snr, packet_len); }
  bool startSendRaw(const uint8_t* bytes, int len) override;
  bool isSendComplete() override;
  void onSendFinished() override;
  void loop() override;
  int getNoiseFloor() const override { return _main.getNoiseFloor(); }
  void triggerNoiseFloorCalibrate(int threshold) override;
  void setCADEnabled(bool enable) override;
  void resetAGC() override;
  bool isInRecvMode() const override;
  // The channel is busy if EITHER radio is receiving a packet. Main hears the neighbourhood, and reports busy
  // while the co-hosted repeater transmits (when the Yagi radio, a few metres away, is deafened anyway) or
  // while the hub is away. The Yagi radio hears only what its antenna points at, but a packet it is
  // part-way through is a real signal that a transmission from either antenna would wreck.
  bool isReceiving() override;
  // What the mesh uses (path SNR, packet scoring, the SNR stored with a message): for a packet both radios
  // heard, the figures of the radio with the BETTER SNR; otherwise those of the one radio that heard it.
  // The two radios' own figures are in rxInfo().
  float getLastRSSI() const override { return _last_rssi; }
  float getLastSNR() const override { return _last_snr; }
  bool getLastRxSource(uint8_t& src, int8_t& main_snr4, int8_t& main_rssi, int8_t& yagi_snr4, int8_t& yagi_rssi) const override;

private:
  enum Via : uint8_t { NONE, MAIN, YAGI };

  struct Print { uint64_t print; unsigned long at; uint8_t src; bool used; };

  mesh::Radio& _main;
  mesh::Radio* _yagi;
  Hooks _hooks;
  bool _yagi_configured, _yagi_mode;
  std::string _yagi_error;

  // the settings the Yagi radio holds now
  bool _params_ok;
  float _p_freq, _p_bw;
  uint8_t _p_sf, _p_cr;
  unsigned long _params_retry_at;
  bool _params_retry_wait;
  uint32_t _params_applied;

  Via _send_via;
  bool _last_send_yagi;

  bool _last_rx_loop;
  RxInfo _last_info;
  float _last_snr, _last_rssi;
  uint32_t _n_recv, _n_sent, _dups, _echoes;
  bool _dup_yagi;
  float _dup_snr, _dup_rssi;

  // A packet read from a radio and not yet handed on: waiting for the other radio's copy (held), or complete (ready).
  struct Held {
    bool used, ready, loop, heard[2];   // heard[0] main, heard[1] Yagi
    uint8_t first;                      // the radio that heard it first (0 main, 1 Yagi)
    int n;
    uint32_t seq;                       // arrival order
    unsigned long arrived, deadline;
    uint64_t print;
    float snr[2], rssi[2];
    uint8_t data[MAX_TRANS_UNIT + 1];
  };
  Held _held[POOL_SLOTS];
  uint32_t _seq;

  Print _seen[16];
  int _seen_next;
  Print _sent[8];
  int _sent_next;

  unsigned long now() const;
  bool paramsCurrent() const;
  void updateYagiParams();
  bool takeEcho(uint64_t print, unsigned long t);
  // Packets the co-hosted repeater transmitted (handed over by the hub as loopback). The Yagi radio hears those
  // transmissions on air a moment later; that copy is our own repeater, not something heard from the mesh.
  Print _own[16];
  int _own_next = 0;
  uint32_t _own_drops = 0;
  void noteOwnRepeater(uint64_t print, unsigned long t);
  bool wasOwnRepeater(uint64_t print, unsigned long t) const;
  bool takeDuplicate(uint8_t src, uint64_t print, unsigned long t);   // a late copy of a packet already handed on
  void rememberHanded(uint8_t src, uint64_t print, unsigned long t);
  Held* freeSlot();
  void letOldestGoIfTooMany();
  bool anyHeld() const { for (int i = 0; i < HOLD_SLOTS; i++) if (_held[i].used) return true; return false; }
  void expireHeld(unsigned long t);
  bool ingest(int idx, int sz);   // one packet from radio idx into the pool; false: nothing read
  bool blocked(const Held& h) const;
  int deliver(uint8_t* bytes, int sz);
  int recvPassThrough(uint8_t* bytes, int sz);
  void setLast(const Held& h);
  static uint64_t fingerprint(const uint8_t* bytes, int len);
};

#endif
