// Unit tests for DualRadio (src/helpers/linux/DualRadio.cpp): the companion's shared radio plus an optional
// Yagi radio, tested with two fake radios against the abstract mesh::Radio interface.
//
// Run: pio test -e native -f test_dual_radio

#include <gtest/gtest.h>

#include "helpers/linux/DualRadio.h"

#include <string.h>
#include <deque>
#include <vector>

namespace {

typedef std::vector<uint8_t> Bytes;

class FakeRadio : public mesh::Radio {
public:
  struct Rx { Bytes data; float snr, rssi; bool loopback; };
  std::deque<Rx> inbox;
  std::vector<Bytes> sent;
  bool start_ok = true, complete = false, busy = false, recv_mode = true;
  int finished = 0, loops = 0, cad_calls = 0, nf_calls = 0, agc_calls = 0;
  float last_snr = 0, last_rssi = 0;
  bool last_loop = false;

  void push(const Bytes& b, float snr = 5, float rssi = -90, bool loop = false) { inbox.push_back({b, snr, rssi, loop}); }
  int recvRaw(uint8_t* bytes, int sz) override {
    if (inbox.empty()) return 0;
    Rx r = inbox.front(); inbox.pop_front();
    memcpy(bytes, r.data.data(), r.data.size());
    last_snr = r.snr; last_rssi = r.rssi; last_loop = r.loopback;
    return (int)r.data.size();
  }
  uint32_t getEstAirtimeFor(int len) override { return 10 * len; }
  float packetScore(float snr, int len) override { return snr; }
  bool startSendRaw(const uint8_t* b, int len) override {
    if (!start_ok) return false;
    sent.push_back(Bytes(b, b + len));
    recv_mode = false;
    return true;
  }
  bool isSendComplete() override { return complete; }
  void onSendFinished() override { finished++; complete = false; recv_mode = true; }
  void loop() override { loops++; }
  int getNoiseFloor() const override { return -110; }
  void triggerNoiseFloorCalibrate(int) override { nf_calls++; }
  void setCADEnabled(bool) override { cad_calls++; }
  void resetAGC() override { agc_calls++; }
  bool isInRecvMode() const override { return recv_mode; }
  bool isReceiving() override { return busy; }
  float getLastRSSI() const override { return last_rssi; }
  float getLastSNR() const override { return last_snr; }
};

struct Rig {
  FakeRadio main, yagi;
  unsigned long clock = 1000;
  bool have_params = true;
  float f = 869.618f, bw = 62.5f; uint8_t sf = 8, cr = 5;
  bool params_take = true;
  int set_calls = 0;
  std::vector<float> applied_freq;
  DualRadio dual;

  Rig() : dual(main, makeHooks()) {}
  DualRadio::Hooks makeHooks() {
    DualRadio::Hooks h;
    h.main_loopback = [this]() { return main.last_loop; };
    h.hub_params = [this](float& ff, float& bb, uint8_t& s, uint8_t& c, int8_t& tx) {
      if (!have_params) return false;
      ff = f; bb = bw; s = sf; c = cr; tx = 22; return true;
    };
    h.yagi_set_params = [this](float ff, float, uint8_t, uint8_t) { set_calls++; if (params_take) applied_freq.push_back(ff); return params_take; };
    h.now = [this]() { return clock; };
    return h;
  }
  void bringUpYagi() { dual.attachYagi(&yagi); dual.loop(); }
};

const Bytes PKT_A = {0x11, 0x01, 0xAA, 0xBB, 0xCC, 0xDD};
const Bytes PKT_B = {0x15, 0x00, 0x01, 0x02, 0x03};
const Bytes PKT_C = {0x09, 0x00, 0x77};

Bytes recv(DualRadio& d) {
  uint8_t buf[256];
  int n = d.recvRaw(buf, sizeof(buf));
  return Bytes(buf, buf + (n > 0 ? n : 0));
}

}  // namespace

// ---------------------------------------------------------------- receiving

// What recvRaw() returned, with the figures that go with it.
struct Got { Bytes data; DualRadio::RxInfo info; float snr, rssi; bool loop; };

// Take everything that is ready now (this is also when what the radios hold is read), then let the clock run
// and take what has become ready. One packet per call, as the Dispatcher asks.
std::vector<Got> drain(Rig& r, unsigned long advance = 0) {
  std::vector<Got> out;
  for (int pass = 0; pass < 2; pass++) {
    if (pass == 1) r.clock += advance;
    for (int i = 0; i < 50; i++) {
      Bytes b = recv(r.dual);
      if (b.empty()) break;
      out.push_back({b, r.dual.rxInfo(), r.dual.getLastSNR(), r.dual.getLastRSSI(), r.dual.lastRxWasLoopback()});
    }
  }
  return out;
}

// One call, nothing waited for.
std::vector<Got> now_(Rig& r) { return drain(r, 0); }

TEST(DualRadio, ReceivesFromBothAndTracksTheSource) {
  Rig r; r.bringUpYagi();
  r.main.push(PKT_A, 6.5f, -80);
  r.yagi.push(PKT_B, -2.25f, -121);
  EXPECT_TRUE(now_(r).empty());                 // each is held for a copy from the other radio
  std::vector<Got> g = drain(r, 500);
  ASSERT_EQ(g.size(), 2u);
  // read in one go, the Yagi radio first
  EXPECT_EQ(g[0].data, PKT_B); EXPECT_EQ(g[1].data, PKT_A);
  EXPECT_EQ(g[1].info.src, DualRadio::MAIN_ONLY);
  EXPECT_EQ(g[0].info.src, DualRadio::YAGI_ONLY);
  EXPECT_FLOAT_EQ(g[0].snr, -2.25f);
  EXPECT_FLOAT_EQ(g[0].rssi, -121);
  EXPECT_FLOAT_EQ(g[0].info.yagi_snr, -2.25f);
  EXPECT_FLOAT_EQ(g[1].info.main_snr, 6.5f); EXPECT_FLOAT_EQ(g[1].info.main_rssi, -80);
  EXPECT_FALSE(g[0].loop);
  EXPECT_TRUE(r.dual.lastRxViaYagi() == false);   // the last one delivered was main's
  EXPECT_EQ(r.dual.getPacketsRecv(), 2u);
}

TEST(DualRadio, SignalFiguresStayWithTheReturnedPacket) {
  Rig r; r.bringUpYagi();
  r.main.push(PKT_A, 7, -70);
  std::vector<Got> g = drain(r, 500);
  ASSERT_EQ(g.size(), 1u);
  // the other radio hears something afterwards: the figures of the packet already returned do not change
  r.yagi.push(PKT_B, 1, -100);
  recv(r.dual);   // reads it into the pool, returns nothing
  EXPECT_FLOAT_EQ(r.dual.getLastSNR(), 7);
  EXPECT_FALSE(r.dual.lastRxViaYagi());
  g = drain(r, 500);
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].data, PKT_B);
  EXPECT_FLOAT_EQ(r.dual.getLastSNR(), 1);
  EXPECT_TRUE(r.dual.lastRxViaYagi());
}

TEST(DualRadio, BothRadiosAreReadWhileSomethingIsHeld) {
  Rig r; r.bringUpYagi();
  for (int i = 0; i < 4; i++) {
    r.main.push(Bytes{0x10, (uint8_t)i, 0x01});
    r.yagi.push(Bytes{0x10, (uint8_t)i, 0x02});
  }
  EXPECT_TRUE(recv(r.dual).empty());     // all held, none ready
  EXPECT_TRUE(r.main.inbox.empty());     // ... but one call has drained both radios
  EXPECT_TRUE(r.yagi.inbox.empty());
  EXPECT_EQ(drain(r, 500).size(), 8u);  // different packets are never merged; all of them come out
}

TEST(DualRadio, LoopbackFlagBelongsToThePacketReturned) {
  Rig r; r.bringUpYagi();
  r.main.push(PKT_A, 12, -30, true);
  std::vector<Got> g = now_(r);          // a loopback packet is not held at all
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].data, PKT_A);
  EXPECT_TRUE(g[0].loop);
  EXPECT_EQ(g[0].info.src, DualRadio::MAIN_ONLY);
  EXPECT_FALSE(r.dual.lastRxViaYagi());
  r.yagi.push(PKT_B);
  g = drain(r, 500);
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].data, PKT_B);
  EXPECT_FALSE(g[0].loop);               // the yagi's packet is never loopback, whatever main last said
  r.main.push(PKT_C, 5, -90, false);
  g = drain(r, 500);
  ASSERT_EQ(g.size(), 1u);
  EXPECT_FALSE(g[0].loop);
}

// ---------------------------------------------------------------- pairing

TEST(DualRadio, YagiFirstThenMainWithinTheWindowIsOneBothDeliveryWithBothFigures) {
  Rig r; r.bringUpYagi();
  r.yagi.push(PKT_A, 9.75f, -75);
  EXPECT_TRUE(now_(r).empty());          // held for main's copy
  r.clock += 53;
  EXPECT_TRUE(r.dual.getPacketsRecv() == 0u);
  r.main.push(PKT_A, -3, -101);
  std::vector<Got> g = now_(r);          // released the moment the copy arrives
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].data, PKT_A);
  EXPECT_EQ(g[0].info.src, DualRadio::BOTH);
  EXPECT_FLOAT_EQ(g[0].info.main_snr, -3); EXPECT_FLOAT_EQ(g[0].info.main_rssi, -101);
  EXPECT_FLOAT_EQ(g[0].info.yagi_snr, 9.75f); EXPECT_FLOAT_EQ(g[0].info.yagi_rssi, -75);
  // the mesh sees the better SNR's pair
  EXPECT_FLOAT_EQ(g[0].snr, 9.75f); EXPECT_FLOAT_EQ(g[0].rssi, -75);
  EXPECT_TRUE(drain(r, 5000).empty());   // nothing more, ever
  EXPECT_EQ(r.dual.getPacketsRecv(), 1u);
  EXPECT_EQ(r.dual.duplicatesDropped(), 1u);
  bool via_yagi; float snr, rssi;
  ASSERT_TRUE(r.dual.lastDuplicate(via_yagi, snr, rssi));
  EXPECT_FALSE(via_yagi); EXPECT_FLOAT_EQ(snr, -3);
}

TEST(DualRadio, BothTakesMainsFiguresForTheMeshWhenMainIsBetter) {
  Rig r; r.bringUpYagi();
  r.yagi.push(PKT_A, -8, -118);
  r.main.push(PKT_A, 4.5f, -92);
  std::vector<Got> g = now_(r);
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].info.src, DualRadio::BOTH);
  EXPECT_FLOAT_EQ(g[0].snr, 4.5f); EXPECT_FLOAT_EQ(g[0].rssi, -92);
  EXPECT_FLOAT_EQ(g[0].info.yagi_snr, -8);
  uint8_t src; int8_t m, mr, y, yr;
  ASSERT_TRUE(r.dual.getLastRxSource(src, m, mr, y, yr));
  EXPECT_EQ(src, 2); EXPECT_EQ(m, 18); EXPECT_EQ(mr, -92); EXPECT_EQ(y, -32); EXPECT_EQ(yr, -118);
}

TEST(DualRadio, YagiOnlyIsDeliveredWhenTheWindowEnds) {
  Rig r; r.bringUpYagi();
  r.yagi.push(PKT_A, 3, -100);
  EXPECT_TRUE(now_(r).empty());
  EXPECT_TRUE(drain(r, DualRadio::PAIR_WAIT_MS - 1).empty());   // still waiting
  std::vector<Got> g = drain(r, 1);
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].info.src, DualRadio::YAGI_ONLY);
  EXPECT_FLOAT_EQ(g[0].info.yagi_snr, 3);
  EXPECT_FLOAT_EQ(g[0].snr, 3); EXPECT_FLOAT_EQ(g[0].rssi, -100);
  EXPECT_TRUE(r.dual.lastRxViaYagi());
  uint8_t src; int8_t m, mr, y, yr;
  ASSERT_TRUE(r.dual.getLastRxSource(src, m, mr, y, yr));
  EXPECT_EQ(src, 1); EXPECT_EQ(y, 12); EXPECT_EQ(yr, -100);
}

TEST(DualRadio, MainOnlyIsDeliveredAfterTheShortWait) {
  Rig r; r.bringUpYagi();
  r.main.push(PKT_A, 6, -80);
  EXPECT_TRUE(now_(r).empty());
  EXPECT_TRUE(drain(r, DualRadio::MAIN_WAIT_MS - 1).empty());
  std::vector<Got> g = drain(r, 1);
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].info.src, DualRadio::MAIN_ONLY);
  EXPECT_FLOAT_EQ(g[0].snr, 6);
  EXPECT_FALSE(r.dual.lastRxViaYagi());
  uint8_t src; int8_t m, mr, y, yr;
  ASSERT_TRUE(r.dual.getLastRxSource(src, m, mr, y, yr));
  EXPECT_EQ(src, 0); EXPECT_EQ(m, 24);
}

TEST(DualRadio, MainFirstThenYagiIsBothToo) {
  Rig r; r.bringUpYagi();
  r.main.push(PKT_A, 2, -105);
  EXPECT_TRUE(now_(r).empty());
  r.clock += 30;
  r.yagi.push(PKT_A, 11, -70);
  std::vector<Got> g = now_(r);
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].info.src, DualRadio::BOTH);
  EXPECT_FLOAT_EQ(g[0].info.main_snr, 2); EXPECT_FLOAT_EQ(g[0].info.yagi_snr, 11);
  EXPECT_FLOAT_EQ(g[0].snr, 11);
  EXPECT_EQ(r.dual.duplicatesDropped(), 1u);
}

TEST(DualRadio, MainsCopyAfterTheWindowIsNotADeliveryButStaysDroppedForTheDuplicateWindow) {
  Rig r; r.bringUpYagi();
  r.yagi.push(PKT_A, 5, -90);
  std::vector<Got> g = drain(r, DualRadio::PAIR_WAIT_MS);
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].info.src, DualRadio::YAGI_ONLY);
  r.clock += 100;                                   // 500 ms after the Yagi heard it
  r.main.push(PKT_A, 5, -90);
  EXPECT_TRUE(drain(r, 0).empty());
  EXPECT_TRUE(drain(r, 100).empty());
  EXPECT_EQ(r.dual.duplicatesDropped(), 1u);
  EXPECT_EQ(r.dual.getPacketsRecv(), 1u);
  // later the same bytes are a new packet
  r.clock += DualRadio::DUP_WINDOW_MS + 1;
  r.main.push(PKT_A);
  g = drain(r, DualRadio::MAIN_WAIT_MS);
  EXPECT_EQ(g.size(), 1u);
}

TEST(DualRadio, YagiCopyAfterMainsShortWaitIsDroppedToo) {
  Rig r; r.bringUpYagi();
  r.main.push(PKT_A);
  ASSERT_EQ(drain(r, DualRadio::MAIN_WAIT_MS).size(), 1u);
  r.yagi.push(PKT_A);
  EXPECT_TRUE(drain(r, 10).empty());
  EXPECT_TRUE(drain(r, 1000).empty());
  EXPECT_EQ(r.dual.duplicatesDropped(), 1u);
}

TEST(DualRadio, SamePacketMuchLaterIsANewOne) {
  Rig r; r.bringUpYagi();
  r.main.push(PKT_A);
  ASSERT_EQ(drain(r, 100).size(), 1u);
  r.clock += DualRadio::DUP_WINDOW_MS + 1;
  r.yagi.push(PKT_A);
  std::vector<Got> g = drain(r, DualRadio::PAIR_WAIT_MS);
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].info.src, DualRadio::YAGI_ONLY);
  EXPECT_EQ(r.dual.duplicatesDropped(), 0u);
}

TEST(DualRadio, SameRadioHearingTheSameBytesTwiceIsNotMerged) {
  Rig r; r.bringUpYagi();
  r.main.push(PKT_A);
  r.main.push(PKT_A);   // not a two-antenna duplicate: leave it to the Mesh's own seen-table, as without a Yagi
  std::vector<Got> g = drain(r, 500);
  ASSERT_EQ(g.size(), 2u);
  EXPECT_EQ(g[0].info.src, DualRadio::MAIN_ONLY); EXPECT_EQ(g[1].info.src, DualRadio::MAIN_ONLY);
  EXPECT_EQ(r.dual.duplicatesDropped(), 0u);
}

TEST(DualRadio, DifferentPacketsAreNeverMerged) {
  Rig r; r.bringUpYagi();
  Bytes a2 = PKT_A; a2.back() ^= 1;   // one bit apart: e.g. a repeater's copy with a path tag added
  r.main.push(PKT_A);
  r.yagi.push(a2);
  std::vector<Got> g = drain(r, 500);
  ASSERT_EQ(g.size(), 2u);
  EXPECT_NE(g[0].info.src, DualRadio::BOTH); EXPECT_NE(g[1].info.src, DualRadio::BOTH);
  EXPECT_EQ(r.dual.duplicatesDropped(), 0u);
}

TEST(DualRadio, AThirdCopyIsNotSwallowedByTheFirstPair) {
  Rig r; r.bringUpYagi();
  r.main.push(PKT_A); r.yagi.push(PKT_A);
  std::vector<Got> g = now_(r);
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].info.src, DualRadio::BOTH);
  EXPECT_TRUE(drain(r, 5).empty());
  r.main.push(PKT_A);   // a fresh arrival on main after the pair was matched up
  g = drain(r, DualRadio::PAIR_WAIT_MS);
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].info.src, DualRadio::MAIN_ONLY);
}

TEST(DualRadio, YagiCopyOfOurOwnRepeaterIsDropped) {
  // The Yagi hears the co-hosted repeater transmit; the hub hands the same packet over as loopback.
  // Only the loopback one is delivered: the Yagi's copy is our own repeater, not the mesh.
  {
    Rig r; r.bringUpYagi();
    r.yagi.push(PKT_A);                       // Yagi's copy first
    r.main.push(PKT_A, 12, -30, true);
    std::vector<Got> g = now_(r);
    ASSERT_EQ(g.size(), 1u);
    EXPECT_TRUE(g[0].loop);
    EXPECT_TRUE(drain(r, 600).empty());
    EXPECT_EQ(r.dual.getPacketsRecv(), 1u);
  }
  {
    Rig r; r.bringUpYagi();
    r.main.push(PKT_A, 12, -30, true);        // loopback first, the on-air copy after the transmission
    std::vector<Got> g = now_(r);
    ASSERT_EQ(g.size(), 1u);
    EXPECT_TRUE(g[0].loop);
    r.yagi.push(PKT_A);
    EXPECT_TRUE(drain(r, 600).empty());
    r.yagi.push(PKT_B);                       // a different packet on the Yagi is still delivered
    g = drain(r, 600);
    ASSERT_EQ(g.size(), 1u);
    EXPECT_EQ(g[0].info.src, DualRadio::YAGI_ONLY);
  }
}

TEST(DualRadio, NothingIsHeldWithoutAYagiRadio) {
  Rig r;                                    // no Yagi attached
  r.main.push(PKT_A, 6, -80);
  r.main.push(PKT_B, 1, -100, true);
  std::vector<Got> g = now_(r);
  ASSERT_EQ(g.size(), 2u);
  EXPECT_EQ(g[0].data, PKT_A); EXPECT_EQ(g[1].data, PKT_B);
  EXPECT_EQ(g[0].info.src, DualRadio::MAIN_ONLY);
  EXPECT_FLOAT_EQ(g[0].snr, 6); EXPECT_TRUE(g[1].loop);
  uint8_t src = 9; int8_t m = 0, mr = 0, y = 0, yr = 0;
  EXPECT_FALSE(r.dual.getLastRxSource(src, m, mr, y, yr));   // an install without a Yagi radio reports no source at all
  EXPECT_EQ(src, 9);
}

TEST(DualRadio, YagiThatFailedToStartHoldsNothing) {
  Rig r;
  r.dual.setYagiConfigured(true);
  r.dual.setYagiFailed("no SPI");
  r.main.push(PKT_A);
  EXPECT_EQ(now_(r).size(), 1u);
}

TEST(DualRadio, OrderOfArrivalIsKeptPerRadio) {
  Rig r; r.bringUpYagi();
  // two Yagi packets: the first has no copy on main, the second does, a moment later
  r.yagi.push(PKT_A, 1, -100);
  EXPECT_TRUE(now_(r).empty());
  r.clock += 20;
  r.yagi.push(PKT_B, 2, -99);
  r.main.push(PKT_B, 3, -98);
  EXPECT_TRUE(now_(r).empty());          // B is complete but does not overtake A, which still waits for its copy
  std::vector<Got> g = drain(r, DualRadio::PAIR_WAIT_MS);
  ASSERT_EQ(g.size(), 2u);
  EXPECT_EQ(g[0].data, PKT_A); EXPECT_EQ(g[0].info.src, DualRadio::YAGI_ONLY);
  EXPECT_EQ(g[1].data, PKT_B); EXPECT_EQ(g[1].info.src, DualRadio::BOTH);
}

TEST(DualRadio, ManyCompletePacketsComeOutOnePerCallInArrivalOrder) {
  Rig r; r.bringUpYagi();
  for (int i = 0; i < 4; i++) {
    r.yagi.push(Bytes{0x10, (uint8_t)i, 0xEE});
    r.main.push(Bytes{0x10, (uint8_t)i, 0xEE});
  }
  Bytes first = recv(r.dual);            // all four merged in one call; one delivered per call
  ASSERT_FALSE(first.empty());
  EXPECT_EQ(first[1], 0);
  for (int i = 1; i < 4; i++) { Bytes b = recv(r.dual); ASSERT_FALSE(b.empty()); EXPECT_EQ(b[1], i); }
  EXPECT_TRUE(recv(r.dual).empty());
  EXPECT_EQ(r.dual.getPacketsRecv(), 4u);
}

TEST(DualRadio, FullPoolLetsTheOldestGoEarlyAndLosesNothing) {
  Rig r; r.bringUpYagi();
  const int N = 12;                      // more than the pool holds, all Yagi-only
  for (int i = 0; i < N; i++) r.yagi.push(Bytes{0x20, (uint8_t)i, 0x01, 0x02}, (float)i, -100);
  std::vector<Got> early;
  for (int k = 0; k < 4; k++) { std::vector<Got> g = now_(r); early.insert(early.end(), g.begin(), g.end()); }
  ASSERT_FALSE(early.empty());           // no clock moved, yet the pool's oldest were released
  EXPECT_LE((int)early.size(), N - DualRadio::HOLD_SLOTS);   // the 9th..12th each let the oldest go
  EXPECT_TRUE(r.yagi.inbox.empty());     // and the radio's queue did not back up
  std::vector<Got> rest = drain(r, DualRadio::PAIR_WAIT_MS);
  early.insert(early.end(), rest.begin(), rest.end());
  ASSERT_EQ((int)early.size(), N);       // every packet once, in order
  for (int i = 0; i < N; i++) {
    EXPECT_EQ(early[i].data[1], i);
    EXPECT_EQ(early[i].info.src, DualRadio::YAGI_ONLY);
    EXPECT_FLOAT_EQ(early[i].info.yagi_snr, (float)i);
  }
  // the one that went early still has a late copy coming: it is dropped, not delivered again
  r.main.push(Bytes{0x20, 0, 0x01, 0x02});
  EXPECT_TRUE(drain(r, 100).empty());
  EXPECT_EQ(r.dual.duplicatesDropped(), 1u);
}

TEST(DualRadio, EarlyReleaseOfTheOldestKeepsItsPairingForOthers) {
  Rig r; r.bringUpYagi();
  for (int i = 0; i < DualRadio::HOLD_SLOTS; i++) r.yagi.push(Bytes{0x20, (uint8_t)i, 0x01}, 1, -100);
  EXPECT_TRUE(now_(r).empty());          // exactly full: all held
  r.main.push(Bytes{0x20, 5, 0x01}, 2, -90);
  std::vector<Got> g = now_(r);
  ASSERT_EQ(g.size(), 0u);               // #5 is complete but #0..#4 (same radio) still wait: order is kept
  g = drain(r, DualRadio::PAIR_WAIT_MS);
  ASSERT_EQ((int)g.size(), DualRadio::HOLD_SLOTS);
  for (int i = 0; i < DualRadio::HOLD_SLOTS; i++) {
    EXPECT_EQ(g[i].data[1], i);
    EXPECT_EQ(g[i].info.src, i == 5 ? DualRadio::BOTH : DualRadio::YAGI_ONLY);
  }
}

TEST(DualRadio, NewPacketsAreReadOnlyWhileThereIsRoom) {
  // a full pool of held packets and a ninth arriving on the same call: nothing is lost either way
  Rig r; r.bringUpYagi();
  for (int i = 0; i < DualRadio::HOLD_SLOTS + 1; i++) r.main.push(Bytes{0x30, (uint8_t)i}, 1, -90);
  std::vector<Got> all;
  for (int k = 0; k < 3; k++) { std::vector<Got> g = now_(r); all.insert(all.end(), g.begin(), g.end()); }
  std::vector<Got> rest = drain(r, DualRadio::MAIN_WAIT_MS);
  all.insert(all.end(), rest.begin(), rest.end());
  ASSERT_EQ((int)all.size(), DualRadio::HOLD_SLOTS + 1);
  for (int i = 0; i < (int)all.size(); i++) EXPECT_EQ(all[i].data[1], i);
}

TEST(DualRadio, OwnYagiTransmissionComingBackOnMainIsDropped) {
  Rig r; r.bringUpYagi();
  r.dual.setYagiMode(true);
  ASSERT_TRUE(r.dual.startSendRaw(PKT_A.data(), (int)PKT_A.size()));
  r.yagi.complete = true;
  ASSERT_TRUE(r.dual.isSendComplete());
  r.dual.onSendFinished();
  r.clock += 800;
  r.main.push(PKT_A, 4, -95, false);   // the repeater's radio heard us; the hub passes it on as an air reception
  EXPECT_TRUE(drain(r, 500).empty());
  EXPECT_EQ(r.dual.selfEchoesDropped(), 1u);
  r.main.push(PKT_A);                   // only once
  EXPECT_EQ(drain(r, 500).size(), 1u);
}

TEST(DualRadio, EchoOfAMainTransmissionIsNotDropped) {
  Rig r; r.bringUpYagi();
  ASSERT_TRUE(r.dual.startSendRaw(PKT_A.data(), (int)PKT_A.size()));   // mode off: via main
  r.main.complete = true; r.dual.isSendComplete(); r.dual.onSendFinished();
  r.main.push(PKT_A);   // not something the hub would send, but the dedupe must not be what hides it
  EXPECT_EQ(drain(r, 500).size(), 1u);
  EXPECT_EQ(r.dual.selfEchoesDropped(), 0u);
}

// ---------------------------------------------------------------- sending

TEST(DualRadio, SendsThroughMainWhenModeIsOff) {
  Rig r; r.bringUpYagi();
  ASSERT_TRUE(r.dual.startSendRaw(PKT_A.data(), (int)PKT_A.size()));
  EXPECT_EQ(r.main.sent.size(), 1u);
  EXPECT_EQ(r.yagi.sent.size(), 0u);
  EXPECT_FALSE(r.dual.lastSendViaYagi());
}

TEST(DualRadio, SendsThroughTheYagiWhenModeIsOnAndItIsReady) {
  Rig r; r.bringUpYagi();
  r.dual.setYagiMode(true);
  ASSERT_TRUE(r.dual.yagiActive());
  ASSERT_TRUE(r.dual.startSendRaw(PKT_A.data(), (int)PKT_A.size()));
  EXPECT_EQ(r.main.sent.size(), 0u);
  ASSERT_EQ(r.yagi.sent.size(), 1u);
  EXPECT_EQ(r.yagi.sent[0], PKT_A);
  EXPECT_TRUE(r.dual.lastSendViaYagi());
}

TEST(DualRadio, CompletionFollowsTheRadioTheSendWentTo) {
  Rig r; r.bringUpYagi();
  r.dual.setYagiMode(true);
  ASSERT_TRUE(r.dual.startSendRaw(PKT_A.data(), (int)PKT_A.size()));
  r.main.complete = true;                 // the wrong radio saying "done" means nothing
  EXPECT_FALSE(r.dual.isSendComplete());
  r.yagi.complete = true;
  EXPECT_TRUE(r.dual.isSendComplete());
  r.dual.onSendFinished();
  EXPECT_EQ(r.yagi.finished, 1);
  EXPECT_EQ(r.main.finished, 0);
  EXPECT_EQ(r.dual.getPacketsSent(), 1u);
  EXPECT_FALSE(r.dual.isSendComplete());  // nothing in flight now
}

TEST(DualRadio, ModeTurnedOnDuringAMainSendDoesNotMoveIt) {
  Rig r; r.bringUpYagi();
  ASSERT_TRUE(r.dual.startSendRaw(PKT_A.data(), (int)PKT_A.size()));
  r.dual.setYagiMode(true);
  r.yagi.complete = true;
  EXPECT_FALSE(r.dual.isSendComplete());
  r.main.complete = true;
  EXPECT_TRUE(r.dual.isSendComplete());
  r.dual.onSendFinished();
  EXPECT_EQ(r.main.finished, 1);
  EXPECT_EQ(r.yagi.finished, 0);
  // the next send follows the new mode
  ASSERT_TRUE(r.dual.startSendRaw(PKT_B.data(), (int)PKT_B.size()));
  EXPECT_EQ(r.yagi.sent.size(), 1u);
}

TEST(DualRadio, ModeTurnedOffDuringAYagiSendDoesNotMoveIt) {
  Rig r; r.bringUpYagi();
  r.dual.setYagiMode(true);
  ASSERT_TRUE(r.dual.startSendRaw(PKT_A.data(), (int)PKT_A.size()));
  r.dual.setYagiMode(false);
  r.yagi.complete = true;
  EXPECT_TRUE(r.dual.isSendComplete());
  r.dual.onSendFinished();
  EXPECT_EQ(r.yagi.finished, 1);
  EXPECT_EQ(r.main.finished, 0);
  EXPECT_TRUE(r.dual.lastSendViaYagi());
  ASSERT_TRUE(r.dual.startSendRaw(PKT_B.data(), (int)PKT_B.size()));
  EXPECT_EQ(r.main.sent.size(), 1u);
}

TEST(DualRadio, FailedYagiStartIsNotRetriedOnMain) {
  Rig r; r.bringUpYagi();
  r.dual.setYagiMode(true);
  r.yagi.start_ok = false;
  EXPECT_FALSE(r.dual.startSendRaw(PKT_A.data(), (int)PKT_A.size()));
  EXPECT_EQ(r.main.sent.size(), 0u);
  r.yagi.start_ok = true;   // and the object is not stuck "sending"
  EXPECT_TRUE(r.dual.startSendRaw(PKT_A.data(), (int)PKT_A.size()));
}

TEST(DualRadio, YagiTransmissionIsNotReadWhileItIsSending) {
  Rig r; r.bringUpYagi();
  r.dual.setYagiMode(true);
  ASSERT_TRUE(r.dual.startSendRaw(PKT_A.data(), (int)PKT_A.size()));
  r.yagi.push(PKT_B);
  EXPECT_TRUE(drain(r, 500).empty());
  EXPECT_EQ(r.yagi.inbox.size(), 1u);   // not read
  r.main.push(PKT_C);
  std::vector<Got> g = drain(r, 500);   // main goes on listening while the Yagi transmits
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].data, PKT_C);
  EXPECT_EQ(g[0].info.src, DualRadio::MAIN_ONLY);
  r.yagi.complete = true; r.dual.isSendComplete(); r.dual.onSendFinished();
  g = drain(r, 500);
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].data, PKT_B);
}

// ---------------------------------------------------------------- absent / failed / params

TEST(DualRadio, WithoutAYagiRadioItIsJustMain) {
  Rig r;
  r.dual.setYagiMode(true);   // a wish with nothing to act on
  EXPECT_FALSE(r.dual.yagiConfigured());
  EXPECT_FALSE(r.dual.yagiInitialised());
  EXPECT_FALSE(r.dual.yagiActive());
  r.main.push(PKT_A);
  EXPECT_EQ(recv(r.dual), PKT_A);
  ASSERT_TRUE(r.dual.startSendRaw(PKT_B.data(), (int)PKT_B.size()));
  EXPECT_EQ(r.main.sent.size(), 1u);
  r.dual.loop();
  EXPECT_EQ(r.set_calls, 0);
  EXPECT_FALSE(r.dual.isReceiving());
  r.main.busy = true;
  EXPECT_TRUE(r.dual.isReceiving());
}

TEST(DualRadio, YagiThatFailedToStartIsReportedAndIgnored) {
  Rig r;
  r.dual.setYagiConfigured(true);
  r.dual.setYagiFailed("SPI device busy");
  r.dual.setYagiMode(true);
  r.dual.loop();
  EXPECT_TRUE(r.dual.yagiConfigured());
  EXPECT_FALSE(r.dual.yagiInitialised());
  EXPECT_STREQ(r.dual.yagiError(), "SPI device busy");
  EXPECT_FALSE(r.dual.yagiActive());
  ASSERT_TRUE(r.dual.startSendRaw(PKT_A.data(), (int)PKT_A.size()));
  EXPECT_EQ(r.main.sent.size(), 1u);
  EXPECT_EQ(r.set_calls, 0);
}

TEST(DualRadio, YagiDoesNotTransmitUntilTheHubParamsAreKnown) {
  Rig r;
  r.have_params = false;
  r.bringUpYagi();
  r.dual.setYagiMode(true);
  EXPECT_FALSE(r.dual.yagiReady());
  EXPECT_EQ(r.set_calls, 0);
  ASSERT_TRUE(r.dual.startSendRaw(PKT_A.data(), (int)PKT_A.size()));
  EXPECT_EQ(r.yagi.sent.size(), 0u);
  EXPECT_EQ(r.main.sent.size(), 1u);
  r.main.complete = true; r.dual.isSendComplete(); r.dual.onSendFinished();
  // it still listens meanwhile
  r.yagi.push(PKT_B);
  { std::vector<Got> g = drain(r, 500); ASSERT_EQ(g.size(), 1u); EXPECT_EQ(g[0].data, PKT_B); }
  // the hub speaks up
  r.have_params = true;
  r.dual.loop();
  EXPECT_EQ(r.set_calls, 1);
  EXPECT_TRUE(r.dual.yagiReady());
  ASSERT_TRUE(r.dual.startSendRaw(PKT_C.data(), (int)PKT_C.size()));
  EXPECT_EQ(r.yagi.sent.size(), 1u);
}

TEST(DualRadio, ParamsAreAppliedAtStartAndAgainOnlyWhenTheHubChangesThem) {
  Rig r; r.bringUpYagi();
  EXPECT_EQ(r.set_calls, 1);
  EXPECT_FLOAT_EQ(r.applied_freq[0], 869.618f);
  r.dual.loop(); r.dual.loop();
  EXPECT_EQ(r.set_calls, 1);
  r.f = 910.525f;
  r.dual.loop();
  EXPECT_EQ(r.set_calls, 2);
  EXPECT_FLOAT_EQ(r.applied_freq[1], 910.525f);
  r.sf = 11;
  r.dual.loop();
  EXPECT_EQ(r.set_calls, 3);
  EXPECT_EQ(r.dual.paramsApplied(), 3u);
}

TEST(DualRadio, ChangedHubReportBlocksTheYagiBeforeLoopAppliesIt) {
  Rig r; r.bringUpYagi();
  r.dual.setYagiMode(true);
  r.bw = 125.0f;   // the report changed; loop() has not run yet
  EXPECT_FALSE(r.dual.yagiReady());
  ASSERT_TRUE(r.dual.startSendRaw(PKT_A.data(), (int)PKT_A.size()));
  EXPECT_EQ(r.yagi.sent.size(), 0u);
  EXPECT_EQ(r.main.sent.size(), 1u);
}

TEST(DualRadio, RetuneWaitsForATransmissionInProgress) {
  Rig r; r.bringUpYagi();
  r.dual.setYagiMode(true);
  ASSERT_TRUE(r.dual.startSendRaw(PKT_A.data(), (int)PKT_A.size()));
  r.f = 915.0f;
  r.dual.loop();
  EXPECT_EQ(r.set_calls, 1);      // not while the Yagi is on air
  r.yagi.complete = true; r.dual.isSendComplete(); r.dual.onSendFinished();
  r.dual.loop();
  EXPECT_EQ(r.set_calls, 2);
}

TEST(DualRadio, RefusedParamsKeepTheYagiSilentAndAreRetriedLater) {
  Rig r;
  r.params_take = false;
  r.bringUpYagi();
  r.dual.setYagiMode(true);
  EXPECT_EQ(r.set_calls, 1);
  EXPECT_FALSE(r.dual.yagiReady());
  r.dual.loop();
  EXPECT_EQ(r.set_calls, 1);      // not hammering the radio on every loop
  r.clock += DualRadio::PARAMS_RETRY_MS + 1;
  r.params_take = true;
  r.dual.loop();
  EXPECT_EQ(r.set_calls, 2);
  EXPECT_TRUE(r.dual.yagiReady());
}

TEST(DualRadio, HubReportGoingAwayStopsYagiTransmissions) {
  Rig r; r.bringUpYagi();
  r.dual.setYagiMode(true);
  EXPECT_TRUE(r.dual.yagiActive());
  r.have_params = false;
  r.dual.loop();
  EXPECT_FALSE(r.dual.yagiActive());
  r.have_params = true;
  r.dual.loop();                  // reported again (a restarted hub): applied again
  EXPECT_TRUE(r.dual.yagiActive());
  EXPECT_EQ(r.set_calls, 2);
}

// ---------------------------------------------------------------- channel busy, housekeeping

TEST(DualRadio, ChannelIsBusyIfEitherRadioIsReceiving) {
  Rig r; r.bringUpYagi();
  EXPECT_FALSE(r.dual.isReceiving());
  r.main.busy = true;
  EXPECT_TRUE(r.dual.isReceiving());      // the neighbourhood, or the repeater on this machine transmitting
  r.main.busy = false; r.yagi.busy = true;
  EXPECT_TRUE(r.dual.isReceiving());      // half a packet from the Yagi's direction: do not wreck it
  r.dual.setYagiMode(true);
  EXPECT_TRUE(r.dual.isReceiving());      // the same whichever antenna would send
  r.yagi.busy = false;
  EXPECT_FALSE(r.dual.isReceiving());
}

TEST(DualRadio, LoopAndMaintenanceReachBothRadios) {
  Rig r; r.bringUpYagi();
  int ml = r.main.loops, yl = r.yagi.loops;
  r.dual.loop();
  EXPECT_EQ(r.main.loops, ml + 1); EXPECT_EQ(r.yagi.loops, yl + 1);
  r.dual.setCADEnabled(true);
  r.dual.triggerNoiseFloorCalibrate(3);
  r.dual.resetAGC();
  EXPECT_EQ(r.main.cad_calls, 1); EXPECT_EQ(r.yagi.cad_calls, 1);
  EXPECT_EQ(r.main.nf_calls, 1); EXPECT_EQ(r.yagi.nf_calls, 1);
  EXPECT_EQ(r.main.agc_calls, 1); EXPECT_EQ(r.yagi.agc_calls, 1);
  EXPECT_EQ(r.dual.getEstAirtimeFor(20), 200u);
  EXPECT_EQ(r.dual.getNoiseFloor(), -110);
  EXPECT_FLOAT_EQ(r.dual.packetScore(3.5f, 10), 3.5f);
}

TEST(DualRadio, RecvModeNeedsBothRadiosListening) {
  Rig r; r.bringUpYagi();
  EXPECT_TRUE(r.dual.isInRecvMode());
  r.dual.setYagiMode(true);
  r.dual.startSendRaw(PKT_A.data(), (int)PKT_A.size());
  EXPECT_FALSE(r.dual.isInRecvMode());
}

TEST(DualRadio, StatsAreCounted) {
  Rig r; r.bringUpYagi();
  r.main.push(PKT_A); r.yagi.push(PKT_B);
  EXPECT_EQ(drain(r, 500).size(), 2u);
  EXPECT_EQ(r.dual.getPacketsRecv(), 2u);
  r.dual.resetStats();
  EXPECT_EQ(r.dual.getPacketsRecv(), 0u);
  EXPECT_EQ(r.dual.getPacketsRecvErrors(), 0u);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
