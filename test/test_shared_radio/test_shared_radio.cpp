// Unit tests for the shared-radio hub and client (src/helpers/linux/SharedRadio.cpp).
//
// Wired into [env:native] via -D MESHCORE_HOST_TEST and the SharedRadio.cpp entry
// in build_src_filter. Linux only (SOCK_SEQPACKET Unix sockets).
//
// Run: pio test -e native -f test_shared_radio

#include <gtest/gtest.h>

#include "helpers/linux/SharedRadio.h"

#include <string.h>
#include <unistd.h>
#include <string>
#include <vector>

namespace {

// Stands in for the real radio driver underneath the hub.
class FakeRadio : public mesh::Radio {
public:
  std::vector<std::vector<uint8_t>> on_air;      // packets "received from the air", not yet read
  std::vector<std::vector<uint8_t>> transmitted; // packets handed to startSendRaw()
  bool sending = false;
  bool send_complete = false;
  bool channel_busy = false;
  int finished_calls = 0;

  int recvRaw(uint8_t* bytes, int sz) override {
    if (on_air.empty()) return 0;
    auto pkt = on_air.front();
    on_air.erase(on_air.begin());
    memcpy(bytes, pkt.data(), pkt.size());
    return (int)pkt.size();
  }
  uint32_t getEstAirtimeFor(int len_bytes) override { return 100 + len_bytes; }
  float packetScore(float snr, int packet_len) override { return 0.5f; }
  bool startSendRaw(const uint8_t* bytes, int len) override {
    transmitted.emplace_back(bytes, bytes + len);
    sending = true;
    send_complete = false;
    return true;
  }
  bool isSendComplete() override { return send_complete; }
  void onSendFinished() override { sending = false; finished_calls++; }
  bool isInRecvMode() const override { return !sending; }
  bool isReceiving() override { return channel_busy; }
  float getLastRSSI() const override { return -90.0f; }
  float getLastSNR() const override { return 7.5f; }
  int getNoiseFloor() const override { return -110; }
};

struct Rig {
  FakeRadio radio;
  SharedRadioHub hub{radio};
  SharedRadioClient client;
  std::string path;

  explicit Rig(const char* tag) {
    path = std::string("/tmp/meshcore-test-radio-") + tag + "-" + std::to_string(getpid());
    EXPECT_TRUE(hub.listen(path.c_str()));
    EXPECT_TRUE(client.connectTo(path.c_str()));
    pump();
  }
  // run both ends a few times so queued socket messages are delivered
  void pump(int rounds = 4) {
    for (int i = 0; i < rounds; i++) { hub.loop(); client.loop(); }
  }
};

std::vector<uint8_t> bytesOf(const char* s) { return std::vector<uint8_t>(s, s + strlen(s)); }

TEST(SharedRadio, ClientLearnsRadioSettings) {
  Rig rig("params");
  float freq, bw; uint8_t sf, cr; int8_t txp;
  rig.hub.setReportedParams(869.618f, 62.5f, 8, 8, 22);
  rig.pump();

  ASSERT_TRUE(rig.client.getHubParams(freq, bw, sf, cr, txp));
  EXPECT_FLOAT_EQ(freq, 869.618f);
  EXPECT_FLOAT_EQ(bw, 62.5f);
  EXPECT_EQ(sf, 8);
  EXPECT_EQ(cr, 8);
  EXPECT_EQ(txp, 22);
  EXPECT_EQ(rig.client.getEstAirtimeFor(40), 140u);   // the hub radio's own estimate
}

TEST(SharedRadio, AirPacketReachesBothNodes) {
  Rig rig("rx");
  rig.radio.on_air.push_back(bytesOf("hello"));

  uint8_t buf[256];
  ASSERT_EQ(rig.hub.recvRaw(buf, 255), 5);          // host node reads it
  EXPECT_EQ(memcmp(buf, "hello", 5), 0);
  EXPECT_FLOAT_EQ(rig.hub.getLastSNR(), 7.5f);
  rig.pump();

  ASSERT_EQ(rig.client.recvRaw(buf, 255), 5);       // and so does the client node
  EXPECT_EQ(memcmp(buf, "hello", 5), 0);
  EXPECT_FLOAT_EQ(rig.client.getLastSNR(), 7.5f);
  EXPECT_FLOAT_EQ(rig.client.getLastRSSI(), -90.0f);
  EXPECT_EQ(rig.client.recvRaw(buf, 255), 0);
}

TEST(SharedRadio, HostTransmitIsHeardByClient) {
  Rig rig("hosttx");
  uint8_t buf[256];

  ASSERT_TRUE(rig.hub.startSendRaw((const uint8_t*)"from-host", 9));
  rig.pump();
  EXPECT_EQ(rig.client.recvRaw(buf, 255), 0);       // not until it has actually gone out
  EXPECT_TRUE(rig.client.isReceiving());            // channel reported busy meanwhile

  rig.radio.send_complete = true;
  ASSERT_TRUE(rig.hub.isSendComplete());
  rig.hub.onSendFinished();
  rig.pump();

  ASSERT_EQ(rig.client.recvRaw(buf, 255), 9);
  EXPECT_EQ(memcmp(buf, "from-host", 9), 0);
  EXPECT_FLOAT_EQ(rig.client.getLastSNR(), shared_radio::LOOPBACK_SNR);
  ASSERT_EQ(rig.radio.transmitted.size(), 1u);      // on air exactly once
}

TEST(SharedRadio, ClientTransmitGoesOnAirAndIsHeardByHost) {
  Rig rig("clienttx");
  uint8_t buf[256];

  ASSERT_TRUE(rig.client.startSendRaw((const uint8_t*)"from-client", 11));
  EXPECT_FALSE(rig.client.isSendComplete());
  rig.pump();

  ASSERT_EQ(rig.radio.transmitted.size(), 1u);
  EXPECT_EQ(rig.radio.transmitted[0], bytesOf("from-client"));
  EXPECT_TRUE(rig.hub.isReceiving());                               // host must hold off
  EXPECT_FALSE(rig.hub.startSendRaw((const uint8_t*)"x", 1));       // and cannot barge in
  EXPECT_EQ(rig.hub.recvRaw(buf, 255), 0);
  EXPECT_FALSE(rig.client.isSendComplete());

  rig.radio.send_complete = true;
  rig.pump();

  EXPECT_TRUE(rig.client.isSendComplete());
  rig.client.onSendFinished();
  EXPECT_EQ(rig.client.getPacketsSent(), 1u);
  EXPECT_EQ(rig.radio.finished_calls, 1);                           // radio returned to receive
  EXPECT_FALSE(rig.hub.isReceiving());

  ASSERT_EQ(rig.hub.recvRaw(buf, 255), 11);                         // host hears its neighbour
  EXPECT_EQ(memcmp(buf, "from-client", 11), 0);
  EXPECT_FLOAT_EQ(rig.hub.getLastSNR(), shared_radio::LOOPBACK_SNR);
  EXPECT_EQ(rig.client.recvRaw(buf, 255), 0);                       // client does not hear itself
}

// The host can ask whether a packet it is handling was sent by the client, so that a repeater can
// decline to re-broadcast its co-hosted node from the same antenna.
TEST(SharedRadio, HostCanTellWhatTheClientSent) {
  Rig rig("fromclient");
  uint8_t buf[256];
  // flood packet, payload type 5: header, path length 0, payload "abc"
  const uint8_t sent[] = { (5 << 2) | 1, 0, 'a', 'b', 'c' };

  EXPECT_FALSE(rig.hub.cameFromClient(5, (const uint8_t*)"abc", 3));   // nothing sent yet
  ASSERT_TRUE(rig.client.startSendRaw(sent, sizeof(sent)));
  rig.pump();
  rig.radio.send_complete = true;
  rig.pump();
  ASSERT_EQ(rig.hub.recvRaw(buf, 255), (int)sizeof(sent));

  EXPECT_TRUE(rig.hub.cameFromClient(5, (const uint8_t*)"abc", 3));
  EXPECT_FALSE(rig.hub.cameFromClient(5, (const uint8_t*)"abd", 3));   // a different payload
  EXPECT_FALSE(rig.hub.cameFromClient(2, (const uint8_t*)"abc", 3));   // a different packet type

  // the same packet, relayed back with two 1-byte hops in its path, is still the client's
  const uint8_t heard[] = { (5 << 2) | 1, 2, 0x60, 0x79, 'a', 'b', 'c' };
  rig.radio.on_air.push_back(std::vector<uint8_t>(heard, heard + sizeof(heard)));
  ASSERT_EQ(rig.hub.recvRaw(buf, 255), (int)sizeof(heard));
  EXPECT_TRUE(rig.hub.cameFromClient(5, buf + 4, 3));

  // something only ever heard on air is not
  const uint8_t other[] = { (5 << 2) | 1, 0, 'x', 'y', 'z' };
  rig.radio.on_air.push_back(std::vector<uint8_t>(other, other + sizeof(other)));
  ASSERT_EQ(rig.hub.recvRaw(buf, 255), (int)sizeof(other));
  EXPECT_FALSE(rig.hub.cameFromClient(5, (const uint8_t*)"xyz", 3));
}

// The client can tell a packet the host node transmitted from one heard on air.
TEST(SharedRadio, ClientKnowsWhatCameFromTheHost) {
  Rig rig("fromhost");
  uint8_t buf[256];

  rig.radio.on_air.push_back(bytesOf("air"));
  ASSERT_EQ(rig.hub.recvRaw(buf, 255), 3);
  rig.pump();
  ASSERT_EQ(rig.client.recvRaw(buf, 255), 3);
  EXPECT_FALSE(rig.client.lastRxWasLoopback());

  ASSERT_TRUE(rig.hub.startSendRaw((const uint8_t*)"host", 4));
  rig.radio.send_complete = true;
  rig.hub.onSendFinished();
  rig.pump();
  ASSERT_EQ(rig.client.recvRaw(buf, 255), 4);
  EXPECT_TRUE(rig.client.lastRxWasLoopback());
}

// A send of the host node that the dispatcher gave up on never went out: the client is not told it was heard.
TEST(SharedRadio, ClientDoesNotHearAHostSendThatTimedOut) {
  Rig rig("hostfail");
  uint8_t buf[256];

  ASSERT_TRUE(rig.hub.startSendRaw((const uint8_t*)"lost", 4));
  EXPECT_FALSE(rig.hub.isSendComplete());
  rig.hub.onSendFinished();   // (what the dispatcher does when the send timed out)
  rig.pump();
  EXPECT_EQ(rig.client.recvRaw(buf, 255), 0);

  ASSERT_TRUE(rig.hub.startSendRaw((const uint8_t*)"sent", 4));   // and the next one is passed on as before
  rig.radio.send_complete = true;
  EXPECT_TRUE(rig.hub.isSendComplete());
  rig.hub.onSendFinished();
  rig.pump();
  ASSERT_EQ(rig.client.recvRaw(buf, 255), 4);
  EXPECT_TRUE(rig.client.lastRxWasLoopback());
}

TEST(SharedRadio, ClientTransmitWaitsForHostTransmit) {
  Rig rig("serial");
  ASSERT_TRUE(rig.hub.startSendRaw((const uint8_t*)"host", 4));
  ASSERT_TRUE(rig.client.startSendRaw((const uint8_t*)"client", 6));
  rig.pump();
  ASSERT_EQ(rig.radio.transmitted.size(), 1u);      // only the host packet so far

  rig.radio.send_complete = true;
  rig.hub.onSendFinished();
  rig.pump();
  ASSERT_EQ(rig.radio.transmitted.size(), 2u);
  EXPECT_EQ(rig.radio.transmitted[1], bytesOf("client"));
}

TEST(SharedRadio, ClientTransmitWaitsForClearChannel) {
  Rig rig("cad");
  rig.radio.channel_busy = true;
  ASSERT_TRUE(rig.client.startSendRaw((const uint8_t*)"client", 6));
  rig.pump();
  EXPECT_TRUE(rig.radio.transmitted.empty());

  rig.radio.channel_busy = false;
  rig.pump();
  EXPECT_EQ(rig.radio.transmitted.size(), 1u);
}

TEST(SharedRadio, ClientHoldsTransmitsWhileHubIsAway) {
  SharedRadioClient client;
  EXPECT_FALSE(client.connectTo("/tmp/meshcore-test-radio-nonexistent"));
  EXPECT_TRUE(client.isReceiving());
  EXPECT_FALSE(client.startSendRaw((const uint8_t*)"x", 1));
}

TEST(SharedRadio, HubWithoutSocketIsPassThrough) {
  FakeRadio radio;
  SharedRadioHub hub(radio);
  EXPECT_FALSE(hub.listen(""));
  radio.on_air.push_back(bytesOf("abc"));
  uint8_t buf[256];
  hub.loop();
  EXPECT_EQ(hub.recvRaw(buf, 255), 3);
  EXPECT_TRUE(hub.startSendRaw((const uint8_t*)"y", 1));
  EXPECT_EQ(radio.transmitted.size(), 1u);
}

}  // namespace

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
