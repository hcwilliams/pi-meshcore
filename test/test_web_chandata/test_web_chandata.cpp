// Unit tests for channel datagrams sent by the web companion's service: MCOimg pictures handed over with
// POST /api/send {"id", "c": "ch:<secret>", "dt": 288, "data": "<hex>"} (docs/pi-meshcore/mcoimg-sending.md,
// section 3). WebChannelOutbox sends them with CMD_SEND_CHANNEL_DATA and treats them exactly as channel texts:
// the same history line states, the same listening for a repeater's copy (by the exact bytes of the packet), the
// same three sendings of the same packet, Cancel, Retry and the file that carries them across a restart.
// WebIncoming must not file our own datagram when a repeater's copy of it comes back.
//
// Like test/test_web_channel, the test plays the node, the clock, the radio and the history file. The native
// build's AES is a mock, so the payload of a packet is a stand-in (FakePort::groupDataPayload); the contract
// scenario "channel picture" checks the real one against a real node.
//
// Run: pio test -e native -f test_web_chandata

#include <gtest/gtest.h>

#include "helpers/linux/WebChannelOutbox.h"
#include "helpers/linux/WebIncoming.h"

#include <ArduinoJson.h>
#include <map>
#include <string>
#include <vector>

namespace {

typedef WebChannelOutbox C;

struct Cmd { std::string frame; C::Port::DoneFn done; };

struct FakePort : C::Port {
  std::deque<Cmd> q;
  std::vector<std::string> lines;
  std::vector<std::pair<std::string, std::string> > own;   // ownDatagram(cid, data hex) calls
  uint64_t mono = 1000000, wall = 1764150000000ULL;
  bool accept = true;
  bool have_name = true;
  std::string name = "Pi";
  std::map<std::string, int> channels;   // secret hex -> slot
  uint32_t seq = 100;

  bool enqueue(const std::string& frame, DoneFn done) override {
    if (!accept) return false;
    Cmd c; c.frame = frame; c.done = done;
    q.push_back(c);
    return true;
  }
  uint64_t nowMs() override { return mono; }
  uint64_t wallMs() override { return wall; }
  uint32_t history(const std::string& line) override { lines.push_back(line); return ++seq; }
  bool selfName(std::string& n) override { n = name; return have_name; }
  int channelIndex(const std::string& s) override { auto it = channels.find(s); return it == channels.end() ? -1 : it->second; }
  std::string groupPayload(const uint8_t secret[16], uint32_t ts, const std::string& n, const std::string& text) override {
    std::string s = "H";
    s.push_back((char)secret[0]);
    s += std::to_string(ts) + "|" + n + "|" + text;
    return s;
  }
  // not crypto: a function of everything the real payload of a datagram depends on (the channel, the type, the data)
  std::string groupDataPayload(const uint8_t secret[16], uint16_t data_type, const std::string& data) override {
    std::string s = "D";
    s.push_back((char)secret[0]);
    s += std::to_string(data_type) + "|" + data;
    return s;
  }
  void ownDatagram(const std::string& cid, const std::string& data_hex) override { own.push_back(std::make_pair(cid, data_hex)); }
  void advance(uint64_t ms) { mono += ms; wall += ms; }
};

std::string secretHex(const char* two) { std::string s; for (int i = 0; i < 16; i++) s += two; return s; }
std::string cidOf(const char* two = "11") { return "ch:" + secretHex(two); }
std::string idOf(int n) { char b[16]; snprintf(b, sizeof(b), "%012x", n); return b; }
std::string hex(const std::string& b) { static const char d[] = "0123456789abcdef"; std::string s; for (unsigned char c : b) { s.push_back(d[c >> 4]); s.push_back(d[c & 15]); } return s; }
std::string varuint(size_t n) { std::string s; do { uint8_t b = n & 0x7F; n >>= 7; if (n) b |= 0x80; s.push_back((char)b); } while (n); return s; }
// the MCO Advanced envelope: name length (varuint), name, subtype/revision byte, body
std::string envelope(const std::string& name, uint8_t sv, const std::string& body) { return varuint(name.size()) + name + std::string(1, (char)sv) + body; }
// a real MCOimg v3 body (the upstream fixture "rawGlobal": 4x2 master4), and the shortest one (a 1x1 solid background)
const std::string V3_BODY("\x7a\x01\x8d\x00\x42\xbe\x01", 7);
const std::string V3_MIN("\x00\x01\x00\xc2", 4);
const std::string PIC = envelope("Pi", 0x13, V3_BODY);
const uint16_t DT = 0x0120;
const uint32_t NOW_S = 1764150000u;

struct Line {
  JsonDocument d;
  explicit Line(const std::string& s) { deserializeJson(d, s); }
  JsonVariant m() { return d["m"]; }
  std::string st() { return d["m"]["st"].as<std::string>(); }
};

// the payload the stand-in makes for a datagram
std::string expectData(const char* two, const std::string& data) {
  uint8_t sec[16];
  for (int i = 0; i < 16; i++) sec[i] = (uint8_t)strtoul(std::string(two).c_str(), NULL, 16);
  FakePort p;
  return p.groupDataPayload(sec, DT, data);
}

// a group packet as LOG_RX_DATA carries it: header, [transport codes], path length, path, payload (type 6: group data)
std::string groupPacket(const std::string& payload, const std::string& path, uint8_t route = 1, uint8_t type = 6) {
  std::string s;
  s.push_back((char)((type << 2) | route));
  if (route == 0 || route == 3) s += std::string(4, '\x01');
  s.push_back((char)path.size());
  s += path;
  return s + payload;
}

struct Rig {
  FakePort p;
  C c;
  Rig() : c(p) {
    p.channels[secretHex("11")] = 2;
    p.channels[secretHex("22")] = 5;
  }
  Line last() { return Line(p.lines.empty() ? std::string("{}") : p.lines.back()); }
  C::OutMsg* msg(const std::string& id) { for (auto& m : const_cast<std::deque<C::OutMsg>&>(c.items())) if (m.id == id) return &m; return NULL; }
  std::string start() {
    c.tick();
    return p.q.empty() ? "" : p.q.back().frame;
  }
  void answer(bool ok = true) {
    if (p.q.empty()) { ADD_FAILURE() << "no command is waiting for an answer"; return; }
    Cmd cmd = p.q.front(); p.q.pop_front();
    std::vector<std::string> r;
    r.push_back(ok ? std::string(1, '\0') : std::string("\x01\x02", 2));
    cmd.done(r);
  }
  void rx(const std::string& pkt, bool loopback = false) { c.onRxPacket((const uint8_t*)pkt.data(), pkt.size(), loopback); }
  std::string payload(const std::string& id) { C::OutMsg* m = msg(id); return m ? m->expected : std::string(); }
};

// CMD_SEND_CHANNEL_DATA as the node expects it: 62, slot, 0xFF (flood, no path), data type (LE), the application data
std::string dataFrame(uint8_t slot, const std::string& data) { return std::string("\x3e", 1) + (char)slot + "\xff\x20\x01" + data; }

}  // namespace

// ================================================================ accepting a picture

TEST(WebChannelData, ANewDatagramIsQueuedAndWrittenLikeAChannelText) {
  Rig t;
  uint32_t s = 0;
  ASSERT_EQ(C::CH_OK, t.c.addData(idOf(1), cidOf(), DT, hex(PIC), &s));
  EXPECT_EQ(101u, s);
  ASSERT_EQ(1u, t.p.lines.size());
  Line l(t.p.lines[0]);
  EXPECT_EQ(cidOf(), l.d["c"].as<std::string>());
  EXPECT_EQ(idOf(1), l.m()["id"].as<std::string>());
  EXPECT_EQ("o", l.m()["d"].as<std::string>());
  EXPECT_TRUE(l.m()["t"].is<const char*>()) << "\"t\" is there, and empty";
  EXPECT_EQ("", l.m()["t"].as<std::string>());
  EXPECT_EQ(NOW_S, l.m()["ts"].as<uint32_t>());
  EXPECT_EQ(1, l.m()["ob"].as<int>());
  EXPECT_EQ(0, l.m()["attempt"].as<int>());
  EXPECT_EQ("sending", l.st());
  EXPECT_TRUE(l.m()["sends"].isNull());
  EXPECT_TRUE(l.m()["rep"].isNull());
  EXPECT_TRUE(l.m()["quiet"].isNull());
  EXPECT_TRUE(l.m()["err"].isNull());
  EXPECT_EQ(288, l.m()["dt"].as<int>());
  EXPECT_EQ(hex(PIC), l.m()["data"].as<std::string>());
  EXPECT_EQ("02506913" "7a018d0042be01", l.m()["data"].as<std::string>());
  ASSERT_NE((C::OutMsg*)NULL, t.msg(idOf(1)));
  EXPECT_EQ(C::QUEUED, t.msg(idOf(1))->st);
  EXPECT_EQ(DT, t.msg(idOf(1))->dt);
  EXPECT_EQ(PIC, t.msg(idOf(1))->data);
}

TEST(WebChannelData, RefusesWhatIsNotAPictureForAChannel) {
  Rig t;
  const std::string good = hex(PIC);
  EXPECT_EQ(C::CH_BAD, t.c.addData("zz", cidOf(), DT, good, NULL)) << "bad id";
  EXPECT_EQ(C::CH_BAD, t.c.addData(idOf(1), "c:" + std::string(64, '1'), DT, good, NULL)) << "a contact, not a channel";
  EXPECT_EQ(C::CH_BAD, t.c.addData(idOf(1), cidOf(), 0xFF00, good, NULL)) << "another data type";
  EXPECT_EQ(C::CH_BAD, t.c.addData(idOf(1), cidOf(), 0, good, NULL)) << "data type 0";
  EXPECT_EQ(C::CH_BAD, t.c.addData(idOf(1), cidOf(), DT, "", NULL)) << "no data";
  EXPECT_EQ(C::CH_BAD, t.c.addData(idOf(1), cidOf(), DT, good + "0", NULL)) << "an odd number of hex digits";
  std::string upper = good; upper[good.size() - 1] = 'B'; upper[good.size() - 4] = 'A';
  EXPECT_EQ(C::CH_BAD, t.c.addData(idOf(1), cidOf(), DT, upper, NULL)) << "upper-case hex";
  EXPECT_EQ(C::CH_BAD, t.c.addData(idOf(1), cidOf(), DT, good.substr(0, good.size() - 2) + "zz", NULL)) << "not hex";
  // envelopes that are not well formed, or not an MCOimg v3 picture
#define S(x) std::string(x, sizeof(x) - 1)
  const std::pair<std::string, const char*> bad_envelopes[] = {
    {S("\x86\x80\x80\x80\x80\x00\x13\x7a\x01\x8d\x00"), "a name length of six bytes"},
    {S("\x82\x00Pi\x13\x7a\x01\x8d\x00"), "a name length not in its shortest form"},
    {S("\x09Pi\x13\x7a\x01\x8d\x00"), "a name that runs past the end"},
    {S("\x02Pi"), "no subtype byte"},
    {S("\x02Pi\x14\x7a\x01\x8d\x00"), "subtype byte 0x14 (MCOimg v4)"},
    {S("\x02Pi\x23\x7a\x01\x8d\x00"), "subtype byte 0x23 (another subtype)"},
    {S("\x02Pi\x13\x7a\x01\x8d"), "a body shorter than 4 bytes"},
    {S("\x02\xc3\x28\x13\x7a\x01\x8d\x00"), "a name that is not UTF-8"},
    {S("\x02\xc0\xaf\x13\x7a\x01\x8d\x00"), "an overlong UTF-8 sequence"},
    {S("\x03\xed\xa0\x80\x13\x7a\x01\x8d\x00"), "a UTF-16 surrogate in UTF-8"},
    {S("\x04\xf4\x90\x80\x80\x13\x7a\x01\x8d\x00"), "a code point above U+10FFFF"},
    {S("\x02\xe2\x82\x13\x7a\x01\x8d\x00"), "a truncated UTF-8 sequence"},
  };
#undef S
  for (auto& b : bad_envelopes) EXPECT_EQ(C::CH_BAD, t.c.addData(idOf(1), cidOf(), DT, hex(b.first), NULL)) << b.second;
  EXPECT_EQ(C::CH_BAD, t.c.addData(idOf(1), cidOf(), DT, hex(envelope("Pi", 0x13, std::string(162 - V3_BODY.size(), '\0') + V3_BODY)), NULL)) << "166 bytes";
  EXPECT_EQ(C::CH_NO_CHANNEL, t.c.addData(idOf(1), cidOf("99"), DT, good, NULL));
  EXPECT_TRUE(t.p.lines.empty());
  // what is fine: 165 bytes exactly, the shortest body, an empty name, multi-byte and 128-byte names
  EXPECT_EQ(C::CH_OK, t.c.addData(idOf(1), cidOf(), DT, hex(envelope("Pi", 0x13, std::string(161 - V3_BODY.size(), '\0') + V3_BODY)), NULL)) << "165 bytes";
  EXPECT_EQ(C::CH_OK, t.c.addData(idOf(2), cidOf(), DT, hex(envelope("Pi", 0x13, V3_MIN)), NULL));
  EXPECT_EQ(C::CH_OK, t.c.addData(idOf(3), cidOf(), DT, hex(envelope("", 0x13, V3_BODY)), NULL));
  EXPECT_EQ(C::CH_OK, t.c.addData(idOf(4), cidOf(), DT, hex(envelope("Zo\xc3\xab \xf0\x9f\x99\x82", 0x13, V3_BODY)), NULL));
  EXPECT_EQ(C::CH_OK, t.c.addData(idOf(5), cidOf(), DT, hex(envelope(std::string(128, 'n'), 0x13, V3_BODY)), NULL));
  EXPECT_EQ(5u, t.p.lines.size());
  // the same id again, as a picture or as a text: not taken twice
  EXPECT_EQ(C::CH_DUP, t.c.addData(idOf(1), cidOf(), DT, good, NULL));
  EXPECT_EQ(C::CH_DUP, t.c.add(idOf(1), cidOf(), "a text", NULL));
  EXPECT_EQ(C::CH_DUP, t.c.addData(idOf(1), cidOf("22"), DT, good, NULL)) << "the same id in another channel";
  EXPECT_EQ(5u, t.p.lines.size());
}

TEST(WebChannelData, PicturesAndTextsShareTheLimitOnActiveMessages) {
  Rig t;
  for (size_t i = 0; i < C::MAX_ACTIVE; i++) {
    if (i % 2) ASSERT_EQ(C::CH_OK, t.c.add(idOf((int)i + 1), cidOf(), "m", NULL));
    else ASSERT_EQ(C::CH_OK, t.c.addData(idOf((int)i + 1), cidOf(), DT, hex(PIC), NULL));
  }
  EXPECT_EQ(C::CH_FULL, t.c.addData(idOf(999), cidOf(), DT, hex(PIC), NULL));
  EXPECT_EQ(C::CH_FULL, t.c.add(idOf(998), cidOf(), "m", NULL));
}

// ================================================================ sending

TEST(WebChannelData, SendsTheChannelDataCommand) {
  Rig t;
  t.c.addData(idOf(1), cidOf("22"), DT, hex(PIC), NULL);
  std::string f = t.start();
  ASSERT_EQ(1u, t.p.q.size());
  EXPECT_EQ(hex(dataFrame(5, PIC)), hex(f)) << "62, the slot of that channel, 0xFF (flood), 0x20 0x01, the application data";
  EXPECT_EQ(C::SENDING, t.msg(idOf(1))->st);
  EXPECT_EQ(expectData("22", PIC), t.payload(idOf(1)));
}

TEST(WebChannelData, ADatagramDoesNotWaitForTheNodesName) {
  Rig t;
  t.p.have_name = false;
  t.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  t.c.add(idOf(2), cidOf(), "a text waits", NULL);
  t.c.tick();
  ASSERT_EQ(1u, t.p.q.size()) << "the picture goes; the text waits for the name its packet carries";
  EXPECT_EQ(62, (uint8_t)t.p.q.front().frame[0]);
}

TEST(WebChannelData, TheNodeSaysOkAndThePictureIsSentAndListenedFor) {
  Rig t;
  t.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  t.start();
  EXPECT_TRUE(t.p.own.empty()) << "nothing has gone out yet";
  t.answer();
  EXPECT_EQ(C::LISTEN, t.msg(idOf(1))->st);
  Line l = t.last();
  EXPECT_EQ("chsent", l.st());
  EXPECT_EQ(1, l.m()["sends"].as<int>());
  EXPECT_TRUE(l.m()["rep"].isNull());
  EXPECT_TRUE(l.m()["quiet"].isNull());
  EXPECT_EQ(288, l.m()["dt"].as<int>());
  EXPECT_EQ(hex(PIC), l.m()["data"].as<std::string>());
  EXPECT_EQ("", l.m()["t"].as<std::string>());
  EXPECT_EQ(2u, t.p.lines.size());
  ASSERT_EQ(1u, t.p.own.size()) << "the service is told a datagram of ours went out (so a copy heard back is not filed as received)";
  EXPECT_EQ(cidOf(), t.p.own[0].first);
  EXPECT_EQ(hex(PIC), t.p.own[0].second);
}

TEST(WebChannelData, NobodyHeardSendsThreeTimesTheSameBytesThenQuiet) {
  Rig t;
  t.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  std::string first = t.start();
  t.answer();
  std::string payload = t.payload(idOf(1));
  t.p.advance(14999);
  t.c.tick();
  EXPECT_TRUE(t.p.q.empty()) << "still listening";
  t.p.advance(2);
  std::string second = t.start();
  EXPECT_EQ(hex(first), hex(second)) << "the same frame: the same bytes on air (receivers and repeaters take it for the same packet)";
  t.answer();
  EXPECT_EQ(2, t.last().m()["sends"].as<int>());
  t.p.advance(15000);
  std::string third = t.start();
  EXPECT_EQ(hex(first), hex(third));
  t.answer();
  EXPECT_EQ(payload, t.payload(idOf(1)));
  EXPECT_EQ(3u, t.p.own.size()) << "told after each sending";
  t.p.advance(15000);
  size_t before = t.p.lines.size();
  t.c.tick();
  EXPECT_TRUE(t.p.q.empty()) << "no fourth sending";
  ASSERT_EQ(before + 1, t.p.lines.size());
  Line l = t.last();
  EXPECT_EQ("chsent", l.st());
  EXPECT_EQ(3, l.m()["sends"].as<int>());
  EXPECT_EQ(1, l.m()["quiet"].as<int>());
  EXPECT_EQ(hex(PIC), l.m()["data"].as<std::string>());
  EXPECT_TRUE(t.msg(idOf(1)) == NULL) << "over: dropped from the outbox";
}

TEST(WebChannelData, ARepeatersCopyStopsTheResendingEachRepeaterCountsOnce) {
  Rig t;
  t.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  t.start();
  t.answer();
  std::string pl = t.payload(idOf(1));
  t.rx(groupPacket(pl, "\x5a"));
  Line l = t.last();
  EXPECT_EQ(1, l.m()["rep"].as<int>());
  EXPECT_EQ("chsent", l.st());
  EXPECT_EQ(288, l.m()["dt"].as<int>());
  t.rx(groupPacket(pl, "\x5a"));
  t.rx(groupPacket(pl, std::string("\x01\x7b", 2)));   // another repeater: the last hop is what counts
  EXPECT_EQ(2u, t.msg(idOf(1))->relays.size());
  EXPECT_EQ(2, t.last().m()["rep"].as<int>());
  t.p.advance(15000);
  t.c.tick();
  EXPECT_TRUE(t.p.q.empty()) << "heard: not sent again";
  EXPECT_EQ(2, t.last().m()["rep"].as<int>());
  EXPECT_EQ(1, t.last().m()["sends"].as<int>());
  EXPECT_TRUE(t.last().m()["quiet"].isNull());
  EXPECT_TRUE(t.msg(idOf(1)) == NULL);
}

TEST(WebChannelData, WhatDoesNotCountAsARepeatersCopy) {
  Rig t;
  t.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  t.start();
  t.answer();
  std::string pl = t.payload(idOf(1));
  size_t lines = t.p.lines.size();
  t.rx(groupPacket(pl, "\x5a"), true);                          // from the repeater on this machine
  t.rx(groupPacket(pl, ""));                                    // heard first-hand with no hop: our own packet
  t.rx(groupPacket(pl, "\x5a", 2));                             // a direct-route packet
  t.rx(groupPacket(pl, "\x5a", 1, 5));                          // a group TEXT packet with these bytes
  t.rx(groupPacket(pl, "\x5a", 1, 2));                          // not a group packet at all
  t.rx(groupPacket(expectData("11", envelope("Pi", 0x13, V3_MIN)), "\x5a"));   // another picture
  t.rx(groupPacket(expectData("22", PIC), "\x5a"));             // the same picture in another channel
  t.rx(groupPacket(pl + "x", "\x5a"));
  t.rx(groupPacket(pl.substr(0, pl.size() - 1), "\x5a"));
  EXPECT_EQ(lines, t.p.lines.size());
  EXPECT_TRUE(t.msg(idOf(1))->relays.empty());
  t.rx(groupPacket(pl, "\x5a", 0));                             // a flood with transport codes counts
  EXPECT_EQ(1u, t.msg(idOf(1))->relays.size());
}

TEST(WebChannelData, APictureAndATextInFlightTogetherAreEachWatchedByTheirOwnPacket) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "a text", NULL);
  t.c.addData(idOf(2), cidOf(), DT, hex(PIC), NULL);
  t.c.tick();
  ASSERT_EQ(2u, t.p.q.size());
  EXPECT_EQ(3, (uint8_t)t.p.q[0].frame[0]);
  EXPECT_EQ(62, (uint8_t)t.p.q[1].frame[0]);
  t.answer();
  t.answer();
  std::string ptext = t.payload(idOf(1)), ppic = t.payload(idOf(2));
  EXPECT_NE(ptext, ppic);
  // the text's packet counts for the text only (as a group text), the picture's for the picture only
  t.rx(groupPacket(ptext, "\x5a", 1, 5));
  EXPECT_EQ(1u, t.msg(idOf(1))->relays.size());
  EXPECT_EQ(0u, t.msg(idOf(2))->relays.size());
  t.rx(groupPacket(ptext, "\x6b", 1, 6));   // the text's bytes as group data: not the picture
  EXPECT_EQ(0u, t.msg(idOf(2))->relays.size());
  t.p.advance(15001);
  t.c.tick();
  ASSERT_EQ(1u, t.p.q.size()) << "only the picture, nobody heard passing it on, is sent again";
  EXPECT_EQ(hex(dataFrame(2, PIC)), hex(t.p.q.front().frame));
  t.answer();
  EXPECT_EQ(2, Line(t.p.lines.back()).m()["sends"].as<int>());
  EXPECT_EQ(288, Line(t.p.lines.back()).m()["dt"].as<int>());
  EXPECT_TRUE(t.msg(idOf(1)) == NULL);
  t.rx(groupPacket(ppic, "\x7b"));
  EXPECT_EQ(1u, t.msg(idOf(2))->relays.size());
}

// ================================================================ when the node says no

TEST(WebChannelData, FirstSendingRefusedFailsAsForAText) {
  Rig t;
  t.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  t.start();
  t.answer(false);
  Line l = t.last();
  EXPECT_EQ("fail", l.st());
  EXPECT_EQ("The node refused the message", l.m()["err"].as<std::string>());
  EXPECT_TRUE(l.m()["sends"].isNull());
  EXPECT_EQ(288, l.m()["dt"].as<int>());
  EXPECT_EQ(C::FAIL, t.msg(idOf(1))->st);
  EXPECT_TRUE(t.p.own.empty()) << "nothing went out";
  Rig u;
  u.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  u.p.accept = false;
  u.c.tick();
  EXPECT_EQ("fail", u.last().st());
  EXPECT_EQ("The node refused the message", u.last().m()["err"].as<std::string>());
}

TEST(WebChannelData, ChannelGoneBeforeTheFirstSendingFailsMovedChannelIsFollowed) {
  Rig t;
  t.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  t.p.channels.clear();
  t.c.tick();
  EXPECT_EQ("fail", t.last().st());
  EXPECT_EQ("That channel is not on the node", t.last().m()["err"].as<std::string>());
  Rig u;
  u.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  u.start();
  u.answer();
  u.p.channels[secretHex("11")] = 7;
  u.p.advance(15001);
  EXPECT_EQ(hex(dataFrame(7, PIC)), hex(u.start()));
}

// ================================================================ cancel and retry

TEST(WebChannelData, CancelBeforeItWentOutFailsCancelWhileListeningStaysSent) {
  Rig t;
  t.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  ASSERT_EQ(C::CH_OK, t.c.cancel(idOf(1)));
  EXPECT_EQ("fail", t.last().st());
  EXPECT_EQ("Cancelled", t.last().m()["err"].as<std::string>());
  EXPECT_EQ(288, t.last().m()["dt"].as<int>());
  t.c.tick();
  EXPECT_TRUE(t.p.q.empty());
  Rig u;
  u.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  u.start();
  u.answer();
  ASSERT_EQ(C::CH_OK, u.c.cancel(idOf(1)));
  Line l = u.last();
  EXPECT_EQ("chsent", l.st());
  EXPECT_EQ(1, l.m()["sends"].as<int>());
  EXPECT_TRUE(l.m()["quiet"].isNull());
  u.p.advance(60000);
  u.c.tick();
  EXPECT_TRUE(u.p.q.empty());
  EXPECT_EQ(C::CH_NOT_FOUND, u.c.cancel(idOf(1)));
}

TEST(WebChannelData, RetryAfterFailureSendsTheSameBytes) {
  Rig t;
  t.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  std::string first = t.start();
  t.answer(false);
  t.p.advance(5000);
  uint32_t s = 0;
  ASSERT_EQ(C::CH_OK, t.c.retry(idOf(1), "", "", &s));
  Line l = t.last();
  EXPECT_EQ("sending", l.st());
  EXPECT_TRUE(l.m()["err"].isNull());
  EXPECT_EQ(NOW_S + 5, l.m()["ts"].as<uint32_t>());
  EXPECT_EQ(288, l.m()["dt"].as<int>());
  EXPECT_EQ(hex(PIC), l.m()["data"].as<std::string>());
  EXPECT_EQ(hex(first), hex(t.start())) << "the same command: a failed picture never went out";
  t.answer();
  EXPECT_EQ(1, t.last().m()["sends"].as<int>());
  // retryData of a failed picture the outbox holds: the same, whatever cid and data say
  Rig u;
  u.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  u.start();
  u.answer(false);
  ASSERT_EQ(C::CH_OK, u.c.retryData(idOf(1), cidOf(), DT, hex(PIC), NULL));
  EXPECT_EQ(hex(first), hex(u.start()));
}

TEST(WebChannelData, RetryDataAdoptsAPictureTheOutboxNoLongerHolds) {
  Rig t;
  ASSERT_EQ(C::CH_OK, t.c.retryData(idOf(9), cidOf("22"), DT, hex(PIC), NULL));
  Line l = t.last();
  EXPECT_EQ("sending", l.st());
  EXPECT_EQ(1, l.m()["ob"].as<int>());
  EXPECT_EQ(idOf(9), l.m()["id"].as<std::string>());
  EXPECT_EQ(288, l.m()["dt"].as<int>());
  EXPECT_EQ(hex(PIC), l.m()["data"].as<std::string>());
  EXPECT_EQ(hex(dataFrame(5, PIC)), hex(t.start()));
  EXPECT_EQ(C::CH_BAD, t.c.retryData(idOf(8), cidOf("22"), DT, "", NULL)) << "no data";
  EXPECT_EQ(C::CH_BAD, t.c.retryData(idOf(8), cidOf("22"), 0xFF00, hex(PIC), NULL)) << "another data type";
  EXPECT_EQ(C::CH_BAD, t.c.retryData(idOf(8), cidOf("22"), DT, hex(envelope("Pi", 0x14, V3_BODY)), NULL)) << "not MCOimg v3";
  EXPECT_EQ(C::CH_NO_CHANNEL, t.c.retryData(idOf(8), cidOf("99"), DT, hex(PIC), NULL));
  EXPECT_EQ(C::CH_NOT_FOUND, t.c.retryData(idOf(8), "", DT, "", NULL)) << "nothing to adopt";
  EXPECT_EQ(C::CH_CONFLICT, t.c.retryData(idOf(9), cidOf("22"), DT, hex(PIC), NULL)) << "still being sent";
  EXPECT_EQ(C::CH_CONFLICT, t.c.retry(idOf(9), "", "", NULL));
}

TEST(WebChannelData, DroppingAConversationDropsItsPictures) {
  Rig t;
  t.c.addData(idOf(1), cidOf("11"), DT, hex(PIC), NULL);
  t.c.addData(idOf(2), cidOf("22"), DT, hex(PIC), NULL);
  t.c.dropConversation(cidOf("11"));
  EXPECT_TRUE(t.msg(idOf(1)) == NULL);
  EXPECT_NE((C::OutMsg*)NULL, t.msg(idOf(2)));
}

// ================================================================ the file: a restart in the middle

TEST(WebChannelData, FileRoundTripResumesListeningForAPicture) {
  Rig t;
  t.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  std::string frame = t.start();
  t.answer();
  std::string pl = t.payload(idOf(1));
  t.p.advance(5000);
  std::string json = t.c.serialize();

  Rig u;
  u.p.mono = 5;
  u.p.wall = t.p.wall + 2000;
  ASSERT_TRUE(u.c.load(json));
  ASSERT_NE((C::OutMsg*)NULL, u.msg(idOf(1)));
  EXPECT_EQ(C::LISTEN, u.msg(idOf(1))->st);
  EXPECT_EQ(1u, u.msg(idOf(1))->sends);
  EXPECT_EQ(DT, u.msg(idOf(1))->dt);
  EXPECT_EQ(PIC, u.msg(idOf(1))->data);
  EXPECT_EQ(pl, u.msg(idOf(1))->expected);
  u.p.advance(7999);
  u.c.tick();
  EXPECT_TRUE(u.p.q.empty()) << "8 of the 15 s were left";
  u.p.advance(2);
  EXPECT_EQ(hex(frame), hex(u.start())) << "nobody heard: sent again, the same bytes";
  u.answer();
  EXPECT_EQ(2, u.last().m()["sends"].as<int>());
  EXPECT_EQ(hex(PIC), u.last().m()["data"].as<std::string>());
  u.rx(groupPacket(pl, "\x5a"));
  EXPECT_EQ(1u, u.msg(idOf(1))->relays.size()) << "a relay is recognised after the restart";
}

TEST(WebChannelData, FileRoundTripQueuedIsSentAgainAndTextsLoadAsBefore) {
  Rig t;
  t.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  t.c.add(idOf(2), cidOf(), "a text", NULL);
  t.start();   // handed to the node, no answer yet
  Rig u;
  ASSERT_TRUE(u.c.load(t.c.serialize()));
  EXPECT_EQ(C::QUEUED, u.msg(idOf(1))->st);
  EXPECT_EQ(0, u.msg(idOf(2))->dt) << "a text stays a text";
  EXPECT_EQ("a text", u.msg(idOf(2))->text);
  u.c.tick();
  ASSERT_EQ(2u, u.p.q.size());
  EXPECT_EQ(hex(dataFrame(2, PIC)), hex(u.p.q[0].frame));
  // a file of the earlier build (no dt, no data) loads as it did; a picture with bad data is skipped
  Rig w;
  std::string old = "{\"v\":1,\"items\":[{\"id\":\"" + idOf(3) + "\",\"cid\":\"" + cidOf() + "\",\"kind\":\"ch\",\"t\":\"old text\",\"ts\":1,\"st\":\"queued\",\"sends\":0,"
                    "\"relays\":[],\"quiet\":false,\"cancelled\":false,\"err\":\"\",\"exp\":\"\",\"slot\":false,\"due\":0,\"final\":0},"
                    "{\"id\":\"" + idOf(4) + "\",\"cid\":\"" + cidOf() + "\",\"kind\":\"ch\",\"t\":\"\",\"dt\":288,\"data\":\"zz\",\"ts\":1,\"st\":\"queued\",\"sends\":0,"
                    "\"relays\":[],\"quiet\":false,\"cancelled\":false,\"err\":\"\",\"exp\":\"\",\"slot\":false,\"due\":0,\"final\":0}]}";
  ASSERT_TRUE(w.c.load(old));
  ASSERT_NE((C::OutMsg*)NULL, w.msg(idOf(3)));
  EXPECT_EQ("old text", w.msg(idOf(3))->text);
  EXPECT_TRUE(w.msg(idOf(4)) == NULL) << "a picture whose data is not hex is dropped";
}

TEST(WebChannelData, FailedPicturesAreKeptForRetryAcrossARestart) {
  Rig t;
  t.c.addData(idOf(1), cidOf(), DT, hex(PIC), NULL);
  t.start();
  t.answer(false);
  Rig u;
  ASSERT_TRUE(u.c.load(t.c.serialize()));
  EXPECT_EQ(C::FAIL, u.msg(idOf(1))->st);
  ASSERT_EQ(C::CH_OK, u.c.retry(idOf(1), "", "", NULL));
  EXPECT_EQ(hex(dataFrame(2, PIC)), hex(u.start()));
}

// ================================================================ the payload (the native build's crypto is a mock: layout only)

TEST(WebChannelData, PayloadLayoutOfADatagram) {
  uint8_t secret[16];
  for (int i = 0; i < 16; i++) secret[i] = (uint8_t)i;
  // the channel hash byte, the 2-byte MAC, then "data type (LE), length, data" padded to whole 16-byte blocks
  std::string a = C::expectedDataPayload(secret, DT, PIC);   // 3 + 12 = 15 bytes -> one block
  EXPECT_EQ(1u + 2u + 16u, a.size());
  EXPECT_EQ(1u + 2u + 16u, C::expectedDataPayload(secret, DT, std::string(13, 'x')).size());   // 16 -> one block
  EXPECT_EQ(1u + 2u + 32u, C::expectedDataPayload(secret, DT, std::string(14, 'x')).size());   // 17 -> two
  EXPECT_EQ(1u + 2u + 176u, C::expectedDataPayload(secret, DT, std::string(165, 'x')).size()) << "the largest: 168 bytes, 11 blocks";
  EXPECT_EQ(C::expectedPayload(secret, 1, "Pi", "x")[0], a[0]) << "the same channel hash byte as a group text";
}

// ================================================================ WebIncoming: our own picture heard back

namespace {

struct InPort : WebNodePort {
  std::deque<std::pair<std::string, DoneFn> > q;
  std::vector<std::string> lines;
  uint64_t mono = 1000000, wall = 1764150000000ULL;
  int ids = 0;
  bool enqueue(const std::string& frame, DoneFn done) override { q.push_back(std::make_pair(frame, done)); return true; }
  uint64_t nowMs() override { return mono; }
  uint64_t wallMs() override { return wall; }
  uint32_t history(const std::string& line) override { lines.push_back(line); return (uint32_t)lines.size(); }
  void pathChanged(const uint8_t*) override {}
  bool takePath(const std::string&, std::string&) override { return false; }
  std::string newId() override { char b[16]; snprintf(b, sizeof(b), "%012x", ++ids); return b; }
  void advance(uint64_t ms) { mono += ms; wall += ms; }
};

struct InRig {
  InPort p;
  WebNodeCache cache;
  WebIncoming in;
  InRig() : cache(p), in(p, cache) {}
  void answer(const std::string& reply) {
    ASSERT_FALSE(p.q.empty());
    auto c = p.q.front(); p.q.pop_front();
    std::vector<std::string> r;
    if (!reply.empty()) r.push_back(reply);
    c.second(r);
  }
  // the start-up: device query, the name, two channels (Public a1..., another a2...), an empty contact list
  void up() {
    cache.tick();
    std::string dev(20, '\0'); dev[0] = 13; dev[1] = 9; dev[3] = 2;
    answer(dev);
    std::string self(58, '\0'); self[0] = 5;
    answer(self + "Pi");
    for (int i = 0; i < 2; i++) {
      std::string f(50, '\0');
      f[0] = 18; f[1] = (char)i;
      std::string name = i ? "Other" : "Public";
      for (size_t k = 0; k < name.size(); k++) f[2 + k] = name[k];
      for (int k = 0; k < 16; k++) f[34 + k] = (char)(0xA1 + i);
      answer(f);
    }
    answer(std::string("\x02\x00\x00\x00\x00", 5));
    cache.onStreamFrame(std::string("\x04\x00\x00\x00\x00", 5));
    ASSERT_TRUE(cache.ready());
    in.start();
  }
};

const std::string PUBLIC = "ch:a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1", OTHER = "ch:a2a2a2a2a2a2a2a2a2a2a2a2a2a2a2a2";

// RESP_CODE_CHANNEL_DATA_RECV as the node writes it
std::string chanData(uint8_t idx, uint8_t path_len, const std::string& data, uint16_t data_type = 0x0120) {
  std::string f;
  f.push_back(27); f.push_back((char)-12); f.push_back(0); f.push_back(0);
  f.push_back((char)idx);
  f.push_back((char)path_len);
  f.push_back((char)(data_type & 0xFF)); f.push_back((char)(data_type >> 8));
  f.push_back((char)data.size());
  return f + data;
}

}  // namespace

TEST(WebChannelDataEcho, OurOwnPictureHeardBackWithin300sIsNotFiled) {
  InRig t;
  t.up();
  t.in.noteOwnDatagram(PUBLIC, hex(PIC), NOW_S);
  EXPECT_FALSE(t.in.onMessageFrame(chanData(0, 1, PIC))) << "a repeater's copy of our own picture";
  t.p.advance(300000);
  EXPECT_FALSE(t.in.onMessageFrame(chanData(0, 2, PIC))) << "300 s after it went out";
  EXPECT_TRUE(t.p.lines.empty());
  EXPECT_TRUE(t.in.onMessageFrame(chanData(1, 1, PIC))) << "the same bytes in another channel are someone else's";
  t.p.advance(1000);
  EXPECT_TRUE(t.in.onMessageFrame(chanData(0, 1, PIC))) << "301 s after";
  EXPECT_EQ(2u, t.p.lines.size());
}

TEST(WebChannelDataEcho, OtherPicturesAreFiledAsBefore) {
  InRig t;
  t.up();
  t.in.noteOwnDatagram(PUBLIC, hex(PIC), NOW_S);
  std::string renonced = PIC;
  renonced[4] = (char)0x7b;   // the same picture with another nonce: another send
  EXPECT_TRUE(t.in.onMessageFrame(chanData(0, 1, renonced)));
  EXPECT_TRUE(t.in.onMessageFrame(chanData(0, 1, envelope("Ann", 0x13, V3_BODY))));
  EXPECT_EQ(2u, t.p.lines.size());
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
