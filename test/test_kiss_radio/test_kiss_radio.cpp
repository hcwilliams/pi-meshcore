// Unit tests for KissModemRadio (src/helpers/linux/KissModemRadio.cpp).
//
// The radio is driven through a pseudo-terminal; the test plays the modem firmware on
// the master side. Time is a fake clock so timeouts and backoff run instantly.
//
// Run: pio test -e native -f test_kiss_radio

#include <gtest/gtest.h>

#include "helpers/linux/KissModemRadio.h"

#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <string>
#include <vector>

using namespace kiss_radio;

namespace {

unsigned long g_now = 100000;
unsigned long fakeNow() { return g_now; }

typedef std::vector<uint8_t> Bytes;

Bytes bytesOf(const char* s) { return Bytes(s, s + strlen(s)); }

struct Frame {
  uint8_t type;
  Bytes data;
  bool hw() const { return (type & 0x0F) == CMD_SETHARDWARE; }
  uint8_t sub() const { return data.empty() ? 0 : data[0]; }
  Bytes args() const { return data.empty() ? Bytes() : Bytes(data.begin() + 1, data.end()); }
};

uint32_t le32(const Bytes& b, size_t at) {
  return b[at] | (b[at + 1] << 8) | (b[at + 2] << 16) | ((uint32_t)b[at + 3] << 24);
}

// The modem firmware, as far as the radio can tell.
class FakeModem {
public:
  int master = -1;
  std::string link;            // stable path handed to the radio (like /dev/serial/by-id/...)
  std::string slave_path;
  FrameParser parser;
  std::vector<Frame> seen;     // every frame received since clear()

  // behaviour
  bool respond = true;         // answer commands at all
  bool ack_config = true;      // OK for SET_RADIO / SET_TX_POWER
  bool busy = false;           // IS_CHANNEL_BUSY answer
  int16_t noise = -111;
  uint32_t fw_errors = 0;
  bool auto_tx_done = false;   // answer a data frame with TxDone(1) immediately
  bool tx_busy_on_data = false;
  // state the firmware would hold
  Bytes radio_params = Bytes(10, 0);
  uint8_t tx_power = 0;

  explicit FakeModem(const char* tag) {
    link = std::string("/tmp/meshcore-test-kiss-") + tag + "-" + std::to_string(getpid());
    plug();
  }
  ~FakeModem() { unplug(); unlink(link.c_str()); }

  void plug() {
    master = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
    ASSERT_GE(master, 0);
    ASSERT_EQ(grantpt(master), 0);
    ASSERT_EQ(unlockpt(master), 0);
    slave_path = ptsname(master);
    unlink(link.c_str());
    ASSERT_EQ(symlink(slave_path.c_str(), link.c_str()), 0);
    parser.reset();
  }
  void unplug() {
    if (master >= 0) { close(master); master = -1; }
    unlink(link.c_str());
  }
  void clear() { seen.clear(); }

  void sendRaw(const Bytes& b) { ASSERT_GE(master, 0); ASSERT_EQ(write(master, b.data(), b.size()), (ssize_t)b.size()); }
  void sendFrame(uint8_t type, const Bytes& data) {
    Bytes out;
    encodeFrame(out, type, data.data(), (int)data.size());
    sendRaw(out);
  }
  void sendHw(uint8_t sub, const Bytes& args = Bytes()) {
    Bytes d(1, sub);
    d.insert(d.end(), args.begin(), args.end());
    sendFrame(CMD_SETHARDWARE, d);
  }
  void sendData(const Bytes& pkt) { sendFrame(CMD_DATA, pkt); }
  void sendMeta(int8_t snr_x4, int8_t rssi) { sendHw(RESP_RX_META, Bytes{(uint8_t)snr_x4, (uint8_t)rssi}); }

  int count(uint8_t sub) const {
    int n = 0;
    for (auto& f : seen) if (f.hw() && f.sub() == sub) n++;
    return n;
  }
  const Frame* last(uint8_t sub) const {
    for (auto it = seen.rbegin(); it != seen.rend(); ++it) if (it->hw() && it->sub() == sub) return &*it;
    return NULL;
  }
  int dataFrames() const {
    int n = 0;
    for (auto& f : seen) if ((f.type & 0x0F) == CMD_DATA) n++;
    return n;
  }
  const Frame* lastData() const {
    for (auto it = seen.rbegin(); it != seen.rend(); ++it) if ((it->type & 0x0F) == CMD_DATA) return &*it;
    return NULL;
  }

  void poll() {
    if (master < 0) return;
    uint8_t buf[512];
    for (;;) {
      ssize_t n = read(master, buf, sizeof(buf));
      if (n <= 0) break;
      for (ssize_t i = 0; i < n; i++) {
        if (parser.feed(buf[i])) {
          Frame f;
          f.type = parser.frame()[0];
          f.data.assign(parser.frame() + 1, parser.frame() + parser.frameLen());
          seen.push_back(f);
          react(f);
        }
      }
    }
  }

  void react(const Frame& f) {
    if (!respond) return;
    if ((f.type & 0x0F) == CMD_DATA) {
      if (tx_busy_on_data) sendHw(RESP_ERROR, Bytes{ERR_TX_BUSY});
      else if (auto_tx_done) sendHw(RESP_TX_DONE, Bytes{1});
      return;
    }
    if (!f.hw()) return;
    Bytes a = f.args();
    switch (f.sub()) {
      case HW_SET_SIGNAL_REPORT: sendHw(RESP_SIGNAL_REPORT, Bytes{(uint8_t)(a.size() && a[0] ? 1 : 0)}); break;
      case HW_SET_RADIO: radio_params = a; if (ack_config) sendHw(RESP_OK); break;
      case HW_SET_TX_POWER: tx_power = a[0]; if (ack_config) sendHw(RESP_OK); break;
      case HW_GET_RADIO: sendHw(RESP_RADIO, radio_params); break;
      case HW_GET_TX_POWER: sendHw(RESP_TX_POWER, Bytes{tx_power}); break;
      case HW_IS_CHANNEL_BUSY: sendHw(RESP_CHANNEL_BUSY, Bytes{(uint8_t)(busy ? 1 : 0)}); break;
      case HW_GET_NOISE_FLOOR: sendHw(RESP_NOISE_FLOOR, Bytes{(uint8_t)(noise & 0xFF), (uint8_t)((noise >> 8) & 0xFF)}); break;
      case HW_GET_STATS: {
        Bytes s(12, 0);
        s[8] = fw_errors & 0xFF; s[9] = (fw_errors >> 8) & 0xFF;
        sendHw(RESP_STATS, s);
        break;
      }
      default: break;
    }
  }
};

struct Rig {
  FakeModem modem;
  KissModemRadio radio;

  explicit Rig(const char* tag, bool start = true) : modem(tag) {
    g_now = 100000;
    setClockForTest(fakeNow);
    radio.setDevice(modem.link.c_str(), 115200);
    radio.setMaxPower(16);
    radio.setParams(869.618f, 62.5f, 8, 5);
    radio.setTxPower(10);
    if (start) { radio.begin(); pump(); }
  }
  ~Rig() { radio.close(); setClockForTest(NULL); }

  // run both ends, advancing the fake clock by step_ms each round
  void pump(int rounds = 6, int step_ms = 1) {
    for (int i = 0; i < rounds; i++) {
      g_now += step_ms;
      radio.loop();
      modem.poll();
      radio.loop();
    }
  }
  void advance(unsigned long ms, int step = 20) {
    for (unsigned long t = 0; t < ms; t += step) pump(1, step);
  }
};

}  // namespace

// ---------------------------------------------------------------- framing

TEST(KissFraming, EscapesFendAndFesc) {
  Bytes out;
  const uint8_t d[] = {0x01, 0xC0, 0x02, 0xDB, 0x03};
  encodeFrame(out, 0x00, d, sizeof(d));
  Bytes want = {0xC0, 0x00, 0x01, 0xDB, 0xDC, 0x02, 0xDB, 0xDD, 0x03, 0xC0};
  EXPECT_EQ(out, want);
}

TEST(KissFraming, ParserRoundTripAndResync) {
  Bytes out;
  const uint8_t d[] = {0xC0, 0xDB, 0xDC, 0xDD, 0x00};
  encodeFrame(out, 0x06, d, sizeof(d));
  Bytes noisy = {0x55, 0x66, 0xC0, 0xC0};      // garbage then empty frame
  noisy.insert(noisy.end(), out.begin(), out.end());
  FrameParser p;
  int frames = 0;
  for (uint8_t b : noisy) {
    if (p.feed(b)) {
      frames++;
      ASSERT_EQ(p.frameLen(), 1 + (int)sizeof(d));
      EXPECT_EQ(p.frame()[0], 0x06);
      EXPECT_EQ(memcmp(p.frame() + 1, d, sizeof(d)), 0);
    }
  }
  EXPECT_EQ(frames, 1);
}

TEST(KissFraming, OversizeFrameIsDropped) {
  FrameParser p;
  int frames = 0;
  p.feed(FEND);
  for (int i = 0; i < MAX_FRAME + 50; i++) frames += p.feed(0x11);
  frames += p.feed(FEND);
  EXPECT_EQ(frames, 0);
}

// ---------------------------------------------------------------- connect

TEST(KissModemRadio, ConfiguresModemAndBecomesReady) {
  Rig rig("cfg");
  EXPECT_TRUE(rig.radio.isReady());

  ASSERT_EQ(rig.modem.count(HW_SET_SIGNAL_REPORT), 1);
  EXPECT_EQ(rig.modem.last(HW_SET_SIGNAL_REPORT)->args(), Bytes{1});

  // CSMA: no key-up delay, always transmit on a clear channel, 10 ms slot, half duplex
  bool txdelay = false, pers = false, slot = false, tail = false, fd = false;
  for (auto& f : rig.modem.seen) {
    if (f.type == CMD_TXDELAY) { txdelay = true; EXPECT_EQ(f.data, Bytes{0}); }
    if (f.type == CMD_PERSISTENCE) { pers = true; EXPECT_EQ(f.data, Bytes{255}); }
    if (f.type == CMD_SLOTTIME) { slot = true; EXPECT_EQ(f.data, Bytes{1}); }
    if (f.type == CMD_TXTAIL) { tail = true; EXPECT_EQ(f.data, Bytes{0}); }
    if (f.type == CMD_FULLDUPLEX) { fd = true; EXPECT_EQ(f.data, Bytes{0}); }
  }
  EXPECT_TRUE(txdelay && pers && slot && tail && fd);

  const Frame* r = rig.modem.last(HW_SET_RADIO);
  ASSERT_NE(r, nullptr);
  Bytes a = r->args();
  ASSERT_EQ(a.size(), 10u);
  EXPECT_EQ(le32(a, 0), 869618000u);   // Hz
  EXPECT_EQ(le32(a, 4), 62500u);       // Hz
  EXPECT_EQ(a[8], 8);
  EXPECT_EQ(a[9], 5);
  EXPECT_EQ(rig.modem.last(HW_SET_TX_POWER)->args(), Bytes{10});
}

TEST(KissModemRadio, NotReadyUntilModemAcknowledges) {
  Rig rig("ack", false);
  rig.modem.ack_config = false;
  rig.radio.begin();
  rig.pump(10);
  EXPECT_FALSE(rig.radio.isReady());
  EXPECT_TRUE(rig.radio.isReceiving());              // holds transmissions
  EXPECT_FALSE(rig.radio.isInRecvMode());
  EXPECT_FALSE(rig.radio.startSendRaw((const uint8_t*)"x", 1));
  EXPECT_EQ(rig.modem.dataFrames(), 0);

  rig.modem.sendHw(RESP_OK);
  rig.modem.sendHw(RESP_OK);
  rig.pump();
  EXPECT_TRUE(rig.radio.isReady());
  EXPECT_FALSE(rig.radio.isReceiving());
}

TEST(KissModemRadio, ResendsConfigurationIfNotAcknowledged) {
  Rig rig("resend", false);
  rig.modem.ack_config = false;
  rig.radio.begin();
  rig.pump(5);
  EXPECT_EQ(rig.modem.count(HW_SET_RADIO), 1);
  rig.advance(3200);
  EXPECT_EQ(rig.modem.count(HW_SET_RADIO), 2);
}

TEST(KissModemRadio, MissingDeviceIsNotFatalAndIsRetried) {
  Rig rig("missing", false);
  rig.modem.unplug();
  rig.radio.begin();
  rig.advance(3000);
  EXPECT_FALSE(rig.radio.isConnected());
  EXPECT_TRUE(rig.radio.isReceiving());
  rig.modem.plug();
  rig.advance(7000);
  EXPECT_TRUE(rig.radio.isReady());
}

// ---------------------------------------------------------------- receive

TEST(KissModemRadio, ReceivePairsDataWithRxMeta) {
  Rig rig("rx");
  Bytes p1 = {0x11, 0xC0, 0xDB, 0x44, 0xC0};     // contains FEND and FESC
  Bytes p2 = bytesOf("second");
  rig.modem.sendData(p1);
  rig.modem.sendMeta(-10, -97);                   // SNR -2.5 dB (x4), RSSI -97
  rig.modem.sendData(p2);
  rig.modem.sendMeta(30, -60);                    // SNR 7.5 dB
  rig.pump();

  uint8_t buf[256];
  EXPECT_EQ(rig.radio.getLastSNR(), 0.0f);        // nothing returned yet
  ASSERT_EQ(rig.radio.recvRaw(buf, sizeof(buf)), (int)p1.size());
  EXPECT_EQ(Bytes(buf, buf + p1.size()), p1);
  EXPECT_FLOAT_EQ(rig.radio.getLastSNR(), -2.5f);
  EXPECT_FLOAT_EQ(rig.radio.getLastRSSI(), -97.0f);

  ASSERT_EQ(rig.radio.recvRaw(buf, sizeof(buf)), (int)p2.size());
  EXPECT_FLOAT_EQ(rig.radio.getLastSNR(), 7.5f);
  EXPECT_FLOAT_EQ(rig.radio.getLastRSSI(), -60.0f);

  EXPECT_EQ(rig.radio.recvRaw(buf, sizeof(buf)), 0);
  EXPECT_FLOAT_EQ(rig.radio.getLastSNR(), 7.5f);  // describes the packet last returned
  EXPECT_EQ(rig.radio.getPacketsRecv(), 2u);
}

TEST(KissModemRadio, MetaSplitAcrossReadsStillPairs) {
  Rig rig("split");
  rig.modem.sendData(bytesOf("abc"));
  rig.pump(2);                                   // data processed, meta not yet sent
  uint8_t buf[256];
  EXPECT_EQ(rig.radio.recvRaw(buf, sizeof(buf)), 0);   // held for its meta
  rig.modem.sendMeta(8, -80);
  rig.pump(2);
  ASSERT_EQ(rig.radio.recvRaw(buf, sizeof(buf)), 3);
  EXPECT_FLOAT_EQ(rig.radio.getLastSNR(), 2.0f);
  EXPECT_FLOAT_EQ(rig.radio.getLastRSSI(), -80.0f);
}

TEST(KissModemRadio, DataWithoutMetaIsStillDelivered) {
  Rig rig("nometa");
  uint8_t buf[256];
  rig.modem.sendData(bytesOf("one"));
  rig.modem.sendData(bytesOf("two"));            // next data frame ends the wait for "one"
  rig.modem.sendMeta(4, -70);
  rig.pump();
  ASSERT_EQ(rig.radio.recvRaw(buf, sizeof(buf)), 3);
  EXPECT_EQ(memcmp(buf, "one", 3), 0);
  EXPECT_FLOAT_EQ(rig.radio.getLastRSSI(), 0.0f);   // unknown, not borrowed from the next packet
  ASSERT_EQ(rig.radio.recvRaw(buf, sizeof(buf)), 3);
  EXPECT_EQ(memcmp(buf, "two", 3), 0);
  EXPECT_FLOAT_EQ(rig.radio.getLastSNR(), 1.0f);
  EXPECT_FLOAT_EQ(rig.radio.getLastRSSI(), -70.0f);

  rig.modem.sendData(bytesOf("last"));           // nothing follows: released after the wait
  rig.pump(2);
  EXPECT_EQ(rig.radio.recvRaw(buf, sizeof(buf)), 0);
  rig.advance(150);
  EXPECT_EQ(rig.radio.recvRaw(buf, sizeof(buf)), 4);
}

TEST(KissModemRadio, RecvTruncatesToBufferSize) {
  Rig rig("trunc");
  rig.modem.sendData(bytesOf("0123456789"));
  rig.modem.sendMeta(0, -90);
  rig.pump();
  uint8_t buf[4];
  EXPECT_EQ(rig.radio.recvRaw(buf, 4), 4);
}

// ---------------------------------------------------------------- transmit

TEST(KissModemRadio, TransmitCompletesOnTxDone) {
  Rig rig("tx");
  Bytes pkt = {0xC0, 0x01, 0xDB, 0x02};
  ASSERT_TRUE(rig.radio.startSendRaw(pkt.data(), (int)pkt.size()));
  EXPECT_FALSE(rig.radio.isInRecvMode());
  EXPECT_TRUE(rig.radio.isReceiving());
  rig.pump();
  ASSERT_EQ(rig.modem.dataFrames(), 1);
  EXPECT_EQ(rig.modem.lastData()->data, pkt);    // arrives unescaped and intact
  EXPECT_FALSE(rig.radio.isSendComplete());

  EXPECT_FALSE(rig.radio.startSendRaw(pkt.data(), 4));   // one at a time
  rig.modem.sendHw(RESP_TX_DONE, Bytes{1});
  rig.pump();
  EXPECT_TRUE(rig.radio.isSendComplete());
  rig.radio.onSendFinished();
  EXPECT_FALSE(rig.radio.isSendComplete());
  EXPECT_EQ(rig.radio.getPacketsSent(), 1u);
  EXPECT_TRUE(rig.radio.isInRecvMode());
  EXPECT_FALSE(rig.radio.isReceiving());

  rig.modem.auto_tx_done = true;
  ASSERT_TRUE(rig.radio.startSendRaw(pkt.data(), 4));    // can send again
  rig.pump();
  EXPECT_TRUE(rig.radio.isSendComplete());
  rig.radio.onSendFinished();
  EXPECT_EQ(rig.radio.getPacketsSent(), 2u);
}

TEST(KissModemRadio, FailedTransmitCompletesButIsNotCounted) {
  Rig rig("txfail");
  ASSERT_TRUE(rig.radio.startSendRaw((const uint8_t*)"abc", 3));
  rig.pump();
  rig.modem.sendHw(RESP_TX_DONE, Bytes{0});
  rig.pump();
  EXPECT_TRUE(rig.radio.isSendComplete());
  rig.radio.onSendFinished();
  EXPECT_EQ(rig.radio.getPacketsSent(), 0u);
}

TEST(KissModemRadio, LostTxDoneCannotWedgeTheNode) {
  Rig rig("txto");
  ASSERT_TRUE(rig.radio.startSendRaw((const uint8_t*)"abc", 3));
  rig.pump();
  rig.advance(500);
  EXPECT_FALSE(rig.radio.isSendComplete());
  uint32_t limit = rig.radio.getEstAirtimeFor(3) * 3 / 2 + rig.radio.getEstAirtimeFor(255) * 3 / 2 + 1000;
  rig.advance(limit + 200);
  EXPECT_TRUE(rig.radio.isSendComplete());
  rig.radio.onSendFinished();
  EXPECT_EQ(rig.radio.getPacketsSent(), 0u);
  EXPECT_FALSE(rig.radio.isReceiving());
  EXPECT_TRUE(rig.radio.startSendRaw((const uint8_t*)"def", 3));   // usable again
}

TEST(KissModemRadio, TxBusyErrorEndsTheTransmitAndHoldsOffUntilModemIsFree) {
  Rig rig("txbusy");
  rig.modem.tx_busy_on_data = true;
  ASSERT_TRUE(rig.radio.startSendRaw((const uint8_t*)"abc", 3));
  rig.pump();
  EXPECT_TRUE(rig.radio.isSendComplete());       // the mesh is told straight away
  rig.radio.onSendFinished();
  EXPECT_EQ(rig.radio.getPacketsSent(), 0u);

  // the modem still has an earlier packet in flight: do not queue another yet
  EXPECT_TRUE(rig.radio.isReceiving());
  EXPECT_FALSE(rig.radio.startSendRaw((const uint8_t*)"def", 3));
  EXPECT_EQ(rig.modem.dataFrames(), 1);

  rig.modem.tx_busy_on_data = false;
  rig.modem.sendHw(RESP_TX_DONE, Bytes{1});      // the earlier packet finishes
  rig.pump();
  EXPECT_FALSE(rig.radio.isReceiving());
  EXPECT_TRUE(rig.radio.startSendRaw((const uint8_t*)"def", 3));
  EXPECT_EQ(rig.radio.getPacketsSent(), 1u);
}

TEST(KissModemRadio, LateTxDoneAfterMeshTimeoutDoesNotCompleteNextPacket) {
  Rig rig("late");
  ASSERT_TRUE(rig.radio.startSendRaw((const uint8_t*)"abc", 3));
  rig.pump();
  rig.radio.onSendFinished();                    // Dispatcher gave up waiting
  EXPECT_TRUE(rig.radio.isReceiving());          // modem might still be sending
  EXPECT_FALSE(rig.radio.startSendRaw((const uint8_t*)"def", 3));
  rig.modem.sendHw(RESP_TX_DONE, Bytes{1});
  rig.pump();
  EXPECT_FALSE(rig.radio.isSendComplete());
  EXPECT_TRUE(rig.radio.startSendRaw((const uint8_t*)"def", 3));
  EXPECT_FALSE(rig.radio.isSendComplete());
}

TEST(KissModemRadio, RejectsEmptyAndOversizePackets) {
  Rig rig("sizes");
  uint8_t big[300] = {0};
  EXPECT_FALSE(rig.radio.startSendRaw(big, 0));
  EXPECT_FALSE(rig.radio.startSendRaw(big, 256));
  EXPECT_TRUE(rig.radio.startSendRaw(big, 255));
}

// ---------------------------------------------------------------- power

TEST(KissModemRadio, DoesNotTransmitUntilPowerAndParamsAreSet) {
  // The modem's own firmware default may be full power, so the driver must not send on it.
  FakeModem modem("nopower");
  g_now = 100000;
  setClockForTest(fakeNow);
  KissModemRadio radio;
  radio.setDevice(modem.link.c_str(), 115200);
  radio.setMaxPower(16);
  radio.begin();
  auto pump = [&](int rounds, int step) {
    for (int i = 0; i < rounds; i++) { g_now += step; radio.loop(); modem.poll(); radio.loop(); }
  };
  pump(600, 20);                                  // 12 s: well past the config timeouts
  const uint8_t pkt[] = {1, 2, 3};
  EXPECT_TRUE(radio.isReceiving());
  EXPECT_FALSE(radio.startSendRaw(pkt, 3));
  EXPECT_EQ(modem.dataFrames(), 0);

  radio.setParams(910.525f, 62.5f, 7, 5);
  pump(20, 5);
  EXPECT_FALSE(radio.startSendRaw(pkt, 3));       // still no power set
  radio.setTxPower(22);
  pump(20, 5);
  EXPECT_EQ(modem.tx_power, 16);
  EXPECT_TRUE(radio.startSendRaw(pkt, 3));
  radio.close();
  setClockForTest(NULL);
}

TEST(KissModemRadio, PowerIsClampedBeforeItReachesTheModem) {
  Rig rig("clamp", false);
  rig.radio.setTxPower(22);                       // ini default; modem board adds 8 dB
  EXPECT_EQ(rig.radio.txPower(), 16);
  rig.radio.begin();
  rig.pump();
  EXPECT_EQ(rig.modem.last(HW_SET_TX_POWER)->args(), Bytes{16});
  EXPECT_EQ(rig.modem.tx_power, 16);

  rig.radio.setTxPower(14);                       // below the limit: passed through
  rig.pump();
  EXPECT_EQ(rig.modem.tx_power, 14);
  rig.radio.setTxPower(30);
  rig.pump();
  EXPECT_EQ(rig.modem.tx_power, 16);
  for (auto& f : rig.modem.seen)
    if (f.hw() && f.sub() == HW_SET_TX_POWER) EXPECT_LE((int8_t)f.args()[0], 16);
}

TEST(KissModemRadio, ConfiguredLimitIsHonouredAndLoweringItAppliesOnReconnect) {
  Rig rig("clamp2", false);
  rig.radio.setMaxPower(10);
  rig.radio.setTxPower(15);
  rig.radio.begin();
  rig.pump();
  EXPECT_EQ(rig.modem.tx_power, 10);

  rig.radio.setMaxPower(5);                       // lowered later: the next config must obey it
  rig.modem.unplug();
  rig.advance(1000);
  rig.modem.plug();
  rig.advance(8000);
  ASSERT_TRUE(rig.radio.isReady());
  EXPECT_EQ(rig.modem.tx_power, 5);
}

// ---------------------------------------------------------------- reconnect

TEST(KissModemRadio, SurvivesUnplugAndReapplies) {
  Rig rig("replug");
  rig.radio.setParams(868.0f, 125.0f, 10, 6);
  rig.radio.setTxPower(12);
  rig.pump();
  ASSERT_TRUE(rig.radio.isReady());

  // unplug in the middle of a transmit
  ASSERT_TRUE(rig.radio.startSendRaw((const uint8_t*)"abc", 3));
  rig.pump();
  rig.modem.unplug();
  rig.pump(4);
  EXPECT_FALSE(rig.radio.isConnected());
  EXPECT_FALSE(rig.radio.isReady());
  EXPECT_TRUE(rig.radio.isReceiving());          // mesh holds its transmissions
  EXPECT_TRUE(rig.radio.isSendComplete());       // the lost packet does not wedge the mesh
  rig.radio.onSendFinished();
  EXPECT_FALSE(rig.radio.startSendRaw((const uint8_t*)"x", 1));

  rig.advance(2000);                              // still away: keeps retrying quietly
  EXPECT_FALSE(rig.radio.isConnected());

  rig.modem.plug();                               // a new modem with blank settings
  rig.modem.clear();
  rig.modem.radio_params = Bytes(10, 0);
  rig.modem.tx_power = 0;
  rig.advance(8000);
  ASSERT_TRUE(rig.radio.isReady());
  EXPECT_FALSE(rig.radio.isReceiving());
  Bytes a = rig.modem.last(HW_SET_RADIO)->args();
  EXPECT_EQ(le32(a, 0), 868000000u);
  EXPECT_EQ(le32(a, 4), 125000u);
  EXPECT_EQ(a[8], 10);
  EXPECT_EQ(a[9], 6);
  EXPECT_EQ(rig.modem.tx_power, 12);
  EXPECT_EQ(rig.modem.count(HW_SET_SIGNAL_REPORT), 1);

  rig.modem.auto_tx_done = true;                  // and it works again
  ASSERT_TRUE(rig.radio.startSendRaw((const uint8_t*)"abc", 3));
  rig.pump();
  EXPECT_TRUE(rig.radio.isSendComplete());
}

TEST(KissModemRadio, ReappliesSettingsIfModemSilentlyLostThem) {
  Rig rig("reset");
  rig.modem.clear();
  rig.modem.radio_params = Bytes(10, 0);          // modem rebooted but the USB link stayed up
  rig.modem.tx_power = 0;
  rig.advance(6000);                              // slow poll notices
  EXPECT_EQ(le32(rig.modem.radio_params, 0), 869618000u);
  EXPECT_EQ(rig.modem.tx_power, 10);
  EXPECT_TRUE(rig.radio.isReady());
}

TEST(KissModemRadio, SilentModemIsDroppedAndReopened) {
  Rig rig("silent");
  ASSERT_TRUE(rig.radio.isReady());
  rig.modem.respond = false;
  rig.advance(6000);
  EXPECT_FALSE(rig.radio.isReady());
  rig.modem.respond = true;
  rig.advance(8000);
  EXPECT_TRUE(rig.radio.isReady());
}

// ---------------------------------------------------------------- polled state

TEST(KissModemRadio, ChannelBusyIsPolledAndCached) {
  Rig rig("busy");
  rig.advance(200);
  EXPECT_FALSE(rig.radio.isReceiving());

  rig.modem.busy = true;
  rig.advance(200);
  EXPECT_TRUE(rig.radio.isReceiving());

  rig.modem.clear();
  for (int i = 0; i < 20; i++) rig.radio.isReceiving();   // asking is free: no round trip
  rig.pump(1, 0);
  EXPECT_EQ(rig.modem.count(HW_IS_CHANNEL_BUSY), 0);

  rig.advance(1000);                                       // polled at a modest rate
  int polls = rig.modem.count(HW_IS_CHANNEL_BUSY);
  EXPECT_GE(polls, 10);
  EXPECT_LE(polls, 25);

  rig.modem.busy = false;
  rig.advance(200);
  EXPECT_FALSE(rig.radio.isReceiving());
}

TEST(KissModemRadio, NoiseFloorAndErrorStatsArePolled) {
  Rig rig("noise");
  rig.modem.noise = -109;
  rig.modem.fw_errors = 7;
  rig.advance(6000);
  EXPECT_EQ(rig.radio.getNoiseFloor(), -109);
  EXPECT_EQ(rig.radio.getPacketsRecvErrors(), 7u);
  rig.radio.resetStats();
  EXPECT_EQ(rig.radio.getPacketsRecvErrors(), 0u);
  EXPECT_EQ(rig.radio.getPacketsRecv(), 0u);
  rig.modem.fw_errors = 9;
  rig.advance(6000);
  EXPECT_EQ(rig.radio.getPacketsRecvErrors(), 2u);
}

// ---------------------------------------------------------------- local calculations

TEST(KissModemRadio, AirtimeFollowsRadioSettings) {
  KissModemRadio r;
  r.setParams(869.618f, 62.5f, 8, 5);
  uint32_t a100 = r.getEstAirtimeFor(100);
  EXPECT_NEAR((double)a100, 714.0, 3.0);          // SF8 BW62.5 CR4/5, 100 B, 32 symbol preamble
  EXPECT_GT(r.getEstAirtimeFor(255), a100);
  EXPECT_GT(r.getEstAirtimeFor(255), 1000u);

  r.setParams(869.618f, 62.5f, 8, 8);             // more coding = longer
  EXPECT_GT(r.getEstAirtimeFor(100), a100);
  r.setParams(869.618f, 125.0f, 8, 5);            // double the bandwidth = about half
  EXPECT_NEAR((double)r.getEstAirtimeFor(100), 357.0, 3.0);
  r.setParams(869.618f, 62.5f, 11, 5);
  EXPECT_GT(r.getEstAirtimeFor(100), 4 * a100);
}

TEST(KissModemRadio, PacketScoreMatchesRadioLibWrapperFormula) {
  KissModemRadio r;
  r.setParams(869.618f, 62.5f, 8, 5);
  EXPECT_FLOAT_EQ(r.packetScore(-11.0f, 50), 0.0f);                       // below the SF8 threshold (-10)
  EXPECT_FLOAT_EQ(r.packetScore(-5.0f, 64), (5.0f / 10.0f) * 0.75f);
  EXPECT_FLOAT_EQ(r.packetScore(30.0f, 10), 1.0f);                         // capped
}

TEST(KissModemRadio, RepeaterSurfaceStubs) {
  KissModemRadio r;
  EXPECT_FALSE(r.setRxBoostedGainMode(true));
  EXPECT_FALSE(r.getRxBoostedGainMode());
  EXPECT_EQ(r.getPacketsRecv(), 0u);
  EXPECT_NE(r.getRngSeed(), 0u);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
