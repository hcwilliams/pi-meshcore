// Unit tests for the web companion's channel-message outbox (src/helpers/linux/WebChannelOutbox.cpp).
//
// The class has no sockets and no clock: the test plays the node (it answers each command the
// outbox queues), the clock (it moves time forward), the radio (it hands over packets as LOG_RX_DATA
// would) and the history file (it records the lines).
//
// The native build's AES is a mock that does nothing, so the exact payload of a message is given by a
// stand-in here (a function of the secret, time, name and text); that the real thing has the layout
// of the node's own packet is checked by the contract scenarios against a real node.
//
// Run: pio test -e native -f test_web_channel

#include <gtest/gtest.h>

#include "helpers/linux/WebChannelOutbox.h"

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
    // not crypto: a function of everything the real payload depends on
    std::string s = "H";
    s.push_back((char)secret[0]);
    s += std::to_string(ts) + "|" + n + "|" + text;
    return s;
  }
  void advance(uint64_t ms) { mono += ms; wall += ms; }
};

std::string secretHex(const char* two) { std::string s; for (int i = 0; i < 16; i++) s += two; return s; }
std::string cidOf(const char* two = "11") { return "ch:" + secretHex(two); }
std::string idOf(int n) { char b[16]; snprintf(b, sizeof(b), "%012x", n); return b; }

struct Line {
  JsonDocument d;
  explicit Line(const std::string& s) { deserializeJson(d, s); }
  JsonVariant m() { return d["m"]; }
  std::string st() { return d["m"]["st"].as<std::string>(); }
};

// the payload the stand-in makes for a message
std::string expect(const char* two, uint32_t ts, const std::string& text, const std::string& name = "Pi") {
  uint8_t sec[16];
  for (int i = 0; i < 16; i++) sec[i] = (uint8_t)strtoul(std::string(two).c_str(), NULL, 16);
  FakePort p;
  return p.groupPayload(sec, ts, name, text);
}

// a group-text packet as LOG_RX_DATA carries it: header, path length, path, payload
std::string groupPacket(const std::string& payload, const std::string& path, uint8_t route = 1, uint8_t type = 5) {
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
  Line last() { return Line(p.lines.back()); }
  C::OutMsg* msg(const std::string& id) { for (auto& m : const_cast<std::deque<C::OutMsg>&>(c.items())) if (m.id == id) return &m; return NULL; }
  // let the outbox start what it can, and answer the command it queued
  std::string start() {
    c.tick();
    return p.q.empty() ? "" : p.q.back().frame;
  }
  void answer(bool ok = true) {
    Cmd cmd = p.q.front(); p.q.pop_front();
    std::vector<std::string> r;
    r.push_back(ok ? std::string(1, '\0') : std::string("\x01\x02", 2));
    cmd.done(r);
  }
  void rx(const std::string& pkt, bool loopback = false) { c.onRxPacket((const uint8_t*)pkt.data(), pkt.size(), loopback); }
  // what the first message of a test looks like on air
  std::string payload(const std::string& id) { return msg(id)->expected; }
};

}  // namespace

// ---------------------------------------------------------------- accepting a message

TEST(WebChannelOutbox, NewMessageIsQueuedAndWritten) {
  Rig t;
  uint32_t s = 0;
  ASSERT_EQ(C::CH_OK, t.c.add(idOf(1), cidOf(), "hello all", &s));
  EXPECT_EQ(101u, s);
  ASSERT_EQ(1u, t.p.lines.size());
  Line l(t.p.lines[0]);
  EXPECT_EQ(cidOf(), l.d["c"].as<std::string>());
  EXPECT_EQ("sending", l.st());
  EXPECT_EQ(1, l.m()["ob"].as<int>());
  EXPECT_EQ(0, l.m()["attempt"].as<int>());
  EXPECT_EQ("o", l.m()["d"].as<std::string>());
  EXPECT_EQ("hello all", l.m()["t"].as<std::string>());
  EXPECT_EQ(1764150000u, l.m()["ts"].as<uint32_t>());
  EXPECT_TRUE(l.m()["sends"].isNull());
  EXPECT_TRUE(l.m()["rep"].isNull());
  EXPECT_TRUE(l.m()["quiet"].isNull());
  EXPECT_TRUE(l.m()["err"].isNull());
  EXPECT_EQ(C::QUEUED, t.msg(idOf(1))->st);
}

TEST(WebChannelOutbox, RefusesWhatItCannotSend) {
  Rig t;
  EXPECT_EQ(C::CH_BAD, t.c.add("zz", cidOf(), "x", NULL));
  EXPECT_EQ(C::CH_BAD, t.c.add(idOf(1), "c:" + std::string(64, '1'), "x", NULL));
  EXPECT_EQ(C::CH_BAD, t.c.add(idOf(1), cidOf(), "", NULL));
  EXPECT_EQ(C::CH_BAD, t.c.add(idOf(1), cidOf(), std::string(151, 'a'), NULL));
  EXPECT_EQ(C::CH_BAD, t.c.add(idOf(1), cidOf(), std::string("a\0b", 3), NULL));
  EXPECT_EQ(C::CH_NO_CHANNEL, t.c.add(idOf(1), cidOf("99"), "x", NULL));
  EXPECT_TRUE(t.p.lines.empty());
  ASSERT_EQ(C::CH_OK, t.c.add(idOf(1), cidOf(), std::string(150, 'a'), NULL));
  EXPECT_EQ(C::CH_DUP, t.c.add(idOf(1), cidOf(), "again", NULL));
  EXPECT_EQ(1u, t.p.lines.size());
}

TEST(WebChannelOutbox, LimitOnActiveMessages) {
  Rig t;
  for (size_t i = 0; i < C::MAX_ACTIVE; i++) ASSERT_EQ(C::CH_OK, t.c.add(idOf((int)i + 1), cidOf(), "m", NULL));
  EXPECT_EQ(C::CH_FULL, t.c.add(idOf(999), cidOf(), "m", NULL));
}

// ---------------------------------------------------------------- sending

TEST(WebChannelOutbox, SendsTheChannelTextCommand) {
  Rig t;
  t.c.add(idOf(1), cidOf("22"), "hi there", NULL);
  std::string f = t.start();
  ASSERT_EQ(1u, t.p.q.size());
  ASSERT_GE(f.size(), 7u);
  EXPECT_EQ(3, (uint8_t)f[0]);   // CMD_SEND_CHANNEL_TXT_MSG
  EXPECT_EQ(0, (uint8_t)f[1]);   // plain text
  EXPECT_EQ(5, (uint8_t)f[2]);   // the slot of that channel
  uint32_t ts = (uint8_t)f[3] | ((uint8_t)f[4] << 8) | ((uint8_t)f[5] << 16) | ((uint32_t)(uint8_t)f[6] << 24);
  EXPECT_EQ(1764150000u, ts);
  EXPECT_EQ("hi there", f.substr(7));
  EXPECT_EQ(C::SENDING, t.msg(idOf(1))->st);
  EXPECT_EQ(expect("22", 1764150000u, "hi there"), t.payload(idOf(1)));
}

TEST(WebChannelOutbox, WaitsUntilTheNodesNameIsKnown) {
  Rig t;
  t.p.have_name = false;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.c.tick();
  EXPECT_TRUE(t.p.q.empty());
  EXPECT_EQ(C::QUEUED, t.msg(idOf(1))->st);
  t.p.have_name = true;
  t.c.tick();
  EXPECT_EQ(1u, t.p.q.size());
}

TEST(WebChannelOutbox, TheNodeSaysOkAndTheMessageIsSentAndListenedFor) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.start();
  t.answer();
  EXPECT_EQ(C::LISTEN, t.msg(idOf(1))->st);
  Line l = t.last();
  EXPECT_EQ("chsent", l.st());
  EXPECT_EQ(1, l.m()["sends"].as<int>());
  EXPECT_TRUE(l.m()["rep"].isNull());
  EXPECT_TRUE(l.m()["quiet"].isNull());
  EXPECT_EQ(2u, t.p.lines.size());
}

TEST(WebChannelOutbox, NobodyHeardSendsThreeTimesTheSamePacketThenQuiet) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "anyone?", NULL);
  std::string first = t.start();
  t.answer();
  std::string payload = t.payload(idOf(1));
  t.p.advance(14999);
  t.c.tick();
  EXPECT_TRUE(t.p.q.empty()) << "still listening";
  t.p.advance(2);
  std::string second = t.start();
  EXPECT_EQ(first, second) << "the same frame: the same time, the same text";
  t.answer();
  EXPECT_EQ(2, t.last().m()["sends"].as<int>());
  t.p.advance(15000);
  std::string third = t.start();
  EXPECT_EQ(first, third);
  t.answer();
  EXPECT_EQ(payload, t.payload(idOf(1)));
  EXPECT_EQ(3, t.last().m()["sends"].as<int>());
  t.p.advance(15000);
  size_t before = t.p.lines.size();
  t.c.tick();
  EXPECT_TRUE(t.p.q.empty()) << "no fourth sending";
  ASSERT_EQ(before + 1, t.p.lines.size());
  Line l = t.last();
  EXPECT_EQ("chsent", l.st());
  EXPECT_EQ(3, l.m()["sends"].as<int>());
  EXPECT_EQ(1, l.m()["quiet"].as<int>());
  EXPECT_TRUE(l.m()["rep"].isNull());
  EXPECT_TRUE(t.msg(idOf(1)) == NULL) << "over: dropped from the outbox";
}

TEST(WebChannelOutbox, ARepeaterHeardStopsTheResending) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "pass it on", NULL);
  t.start();
  t.answer();
  t.rx(groupPacket(t.payload(idOf(1)), "\x5a"));
  Line l = t.last();
  EXPECT_EQ(1, l.m()["rep"].as<int>());
  EXPECT_TRUE(l.m()["quiet"].isNull());
  EXPECT_EQ("chsent", l.st());
  t.p.advance(15000);
  t.c.tick();
  EXPECT_TRUE(t.p.q.empty()) << "heard: not sent again";
  l = t.last();
  EXPECT_EQ(1, l.m()["sends"].as<int>());
  EXPECT_EQ(1, l.m()["rep"].as<int>());
  EXPECT_TRUE(l.m()["quiet"].isNull());
  EXPECT_TRUE(t.msg(idOf(1)) == NULL);
}

TEST(WebChannelOutbox, EachRepeaterCountsOnce) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.start();
  t.answer();
  std::string pl = t.payload(idOf(1));
  t.rx(groupPacket(pl, "\x5a"));
  t.rx(groupPacket(pl, "\x5a"));
  EXPECT_EQ(1u, t.msg(idOf(1))->relays.size());
  t.rx(groupPacket(pl, "\x01\x7b"));   // another repeater (the last hop is what counts)
  EXPECT_EQ(2u, t.msg(idOf(1))->relays.size());
  EXPECT_EQ(2, t.last().m()["rep"].as<int>());
  t.rx(groupPacket(pl, std::string("\x5a\x7b", 2)));   // the same last hop again, by another way
  EXPECT_EQ(2u, t.msg(idOf(1))->relays.size());
}

TEST(WebChannelOutbox, WhatDoesNotCount) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.start();
  t.answer();
  std::string pl = t.payload(idOf(1));
  size_t lines = t.p.lines.size();
  t.rx(groupPacket(pl, "\x5a"), true);                       // from the repeater on this machine
  t.rx(groupPacket(pl, ""));                                 // heard first-hand with no hop: our own packet echoed
  t.rx(groupPacket(pl, "\x5a", 2));                          // a direct-route packet
  t.rx(groupPacket(pl, "\x5a", 1, 2));                       // not a group text
  t.rx(groupPacket(expect("11", 1764150000u, "y"), "\x5a"));   // another message, as long as this one
  t.rx(groupPacket(pl + "x", "\x5a"));                       // not the same bytes
  t.rx(groupPacket(pl.substr(0, pl.size() - 1), "\x5a"));
  t.rx(std::string("\x15", 1));                              // too short
  EXPECT_EQ(lines, t.p.lines.size());
  EXPECT_TRUE(t.msg(idOf(1))->relays.empty());
  t.rx(groupPacket(pl, "\x5a", 0));                          // a flood with transport codes counts
  EXPECT_EQ(1u, t.msg(idOf(1))->relays.size());
}

TEST(WebChannelOutbox, TwoMessagesAreWatchedEachByItsOwnPacket) {
  // the page had one watch for all: the second message within 15 s orphaned the first
  Rig t;
  t.c.add(idOf(1), cidOf(), "first", NULL);
  t.c.add(idOf(2), cidOf(), "second", NULL);
  t.c.tick();
  ASSERT_EQ(2u, t.p.q.size());
  t.answer();
  t.answer();
  std::string p1 = t.payload(idOf(1)), p2 = t.payload(idOf(2));
  EXPECT_NE(p1, p2);
  t.p.advance(3000);
  t.rx(groupPacket(p2, "\x5a"));   // only the second is passed on
  EXPECT_EQ(0u, t.msg(idOf(1))->relays.size());
  EXPECT_EQ(1u, t.msg(idOf(2))->relays.size());
  t.p.advance(12001);
  t.c.tick();
  // the first, quiet, is sent again; the second is over, heard
  ASSERT_EQ(1u, t.p.q.size());
  EXPECT_EQ("first", t.p.q.front().frame.substr(7));
  t.answer();
  EXPECT_EQ(2, Line(t.p.lines.back()).m()["sends"].as<int>());
  EXPECT_EQ("first", Line(t.p.lines.back()).m()["t"].as<std::string>());
  EXPECT_TRUE(t.msg(idOf(2)) == NULL);
  // and the first goes on to be heard
  t.rx(groupPacket(p1, "\x7b"));
  EXPECT_EQ(1u, t.msg(idOf(1))->relays.size());
  t.p.advance(15000);
  t.c.tick();
  EXPECT_TRUE(t.p.q.empty());
  EXPECT_TRUE(t.msg(idOf(1)) == NULL);
}

TEST(WebChannelOutbox, AtMostEightWatchesAtOnce) {
  Rig t;
  for (int i = 1; i <= 10; i++) t.c.add(idOf(i), cidOf(), "m" + std::to_string(i), NULL);
  t.c.tick();
  EXPECT_EQ(8u, t.p.q.size());
  while (!t.p.q.empty()) t.answer();
  t.c.tick();
  EXPECT_TRUE(t.p.q.empty()) << "the other two wait for a place";
  EXPECT_EQ(C::QUEUED, t.msg(idOf(9))->st);
  // one of them is heard and finishes: its place goes to the next in line
  t.rx(groupPacket(t.payload(idOf(1)), "\x5a"));
  t.p.advance(15001);
  t.c.tick();
  // all but the first resend; the first is over and made room
  EXPECT_GE(t.p.q.size(), 3u);
}

// ---------------------------------------------------------------- when the node says no

TEST(WebChannelOutbox, FirstSendingRefusedFails) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.start();
  t.answer(false);
  Line l = t.last();
  EXPECT_EQ("fail", l.st());
  EXPECT_EQ("The node refused the message", l.m()["err"].as<std::string>());
  EXPECT_TRUE(l.m()["sends"].isNull());
  EXPECT_EQ(C::FAIL, t.msg(idOf(1))->st);
}

TEST(WebChannelOutbox, AnEmptyAnswerIsARefusal) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.start();
  Cmd cmd = t.p.q.front(); t.p.q.pop_front();
  cmd.done(std::vector<std::string>());
  EXPECT_EQ("fail", t.last().st());
}

TEST(WebChannelOutbox, ServiceQueueFullIsARefusal) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.p.accept = false;
  t.c.tick();
  EXPECT_EQ("fail", t.last().st());
  EXPECT_EQ("The node refused the message", t.last().m()["err"].as<std::string>());
}

TEST(WebChannelOutbox, ARepeatThatFailsLeavesItSentAndQuiet) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.start();
  t.answer();
  t.p.advance(15001);
  t.start();
  t.answer(false);
  Line l = t.last();
  EXPECT_EQ("chsent", l.st());
  EXPECT_EQ(1, l.m()["sends"].as<int>());
  EXPECT_EQ(1, l.m()["quiet"].as<int>());
  EXPECT_TRUE(l.m()["err"].isNull());
  EXPECT_TRUE(t.msg(idOf(1)) == NULL);
}

TEST(WebChannelOutbox, NoResendWhenTheChannelIsGone) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.start();
  t.answer();
  t.p.channels.clear();   // the slot was cleared
  t.p.advance(15001);
  t.c.tick();
  EXPECT_TRUE(t.p.q.empty());
  EXPECT_EQ(1, t.last().m()["quiet"].as<int>());
  EXPECT_TRUE(t.msg(idOf(1)) == NULL);
}

TEST(WebChannelOutbox, ChannelGoneBeforeTheFirstSendingFails) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.p.channels.clear();
  t.c.tick();
  EXPECT_EQ("fail", t.last().st());
  EXPECT_TRUE(t.p.q.empty());
}

TEST(WebChannelOutbox, ChannelMovedToAnotherSlotIsFollowed) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.start();
  t.answer();
  t.p.channels[secretHex("11")] = 7;
  t.p.advance(15001);
  std::string f = t.start();
  EXPECT_EQ(7, (uint8_t)f[2]);
}

TEST(WebChannelOutbox, NodeNameChangeBetweenSendingsMakesTheNewPayload) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.start();
  t.answer();
  std::string before = t.payload(idOf(1));
  t.p.name = "Other";
  t.p.advance(15001);
  t.start();
  t.answer();
  EXPECT_NE(before, t.payload(idOf(1)));
  EXPECT_EQ(expect("11", 1764150000u, "x", "Other"), t.payload(idOf(1)));
}

// ---------------------------------------------------------------- cancel and retry

TEST(WebChannelOutbox, CancelBeforeItWentOutFails) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  ASSERT_EQ(C::CH_OK, t.c.cancel(idOf(1)));
  Line l = t.last();
  EXPECT_EQ("fail", l.st());
  EXPECT_EQ("Cancelled", l.m()["err"].as<std::string>());
  t.c.tick();
  EXPECT_TRUE(t.p.q.empty());
}

TEST(WebChannelOutbox, CancelWhileHandedToTheNodeIgnoresItsAnswer) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.start();
  ASSERT_EQ(C::CH_OK, t.c.cancel(idOf(1)));
  size_t lines = t.p.lines.size();
  t.answer();
  EXPECT_EQ(lines, t.p.lines.size());
  EXPECT_EQ("fail", t.last().st());
}

TEST(WebChannelOutbox, CancelWhileListeningStopsTheResendingAndStaysSent) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.start();
  t.answer();
  ASSERT_EQ(C::CH_OK, t.c.cancel(idOf(1)));
  Line l = t.last();
  EXPECT_EQ("chsent", l.st());
  EXPECT_EQ(1, l.m()["sends"].as<int>());
  EXPECT_TRUE(l.m()["quiet"].isNull()) << "no verdict: listening was stopped";
  t.p.advance(60000);
  t.c.tick();
  EXPECT_TRUE(t.p.q.empty());
  EXPECT_EQ(C::CH_NOT_FOUND, t.c.cancel(idOf(1)));
}

TEST(WebChannelOutbox, CancelOfUnknownAndFinished) {
  Rig t;
  EXPECT_EQ(C::CH_NOT_FOUND, t.c.cancel(idOf(7)));
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.start();
  t.answer(false);
  EXPECT_EQ(C::CH_CONFLICT, t.c.cancel(idOf(1)));
}

TEST(WebChannelOutbox, RetryAfterFailureStartsAgain) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.start();
  t.answer(false);
  t.p.advance(5000);
  uint32_t s = 0;
  ASSERT_EQ(C::CH_OK, t.c.retry(idOf(1), "", "", &s));
  Line l = t.last();
  EXPECT_EQ("sending", l.st());
  EXPECT_TRUE(l.m()["err"].isNull());
  EXPECT_EQ(1764150005u, l.m()["ts"].as<uint32_t>());
  std::string f = t.start();
  EXPECT_EQ(3, (uint8_t)f[0]);
  t.answer();
  EXPECT_EQ(1, t.last().m()["sends"].as<int>());
}

TEST(WebChannelOutbox, RetryNeedsAFailedMessage) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  EXPECT_EQ(C::CH_CONFLICT, t.c.retry(idOf(1), "", "", NULL));
  EXPECT_EQ(C::CH_NOT_FOUND, t.c.retry(idOf(5), "", "", NULL));
}

TEST(WebChannelOutbox, RetryAdoptsAMessageThePageSentItself) {
  Rig t;
  ASSERT_EQ(C::CH_OK, t.c.retry(idOf(9), cidOf("22"), "from before", NULL));
  Line l = t.last();
  EXPECT_EQ("sending", l.st());
  EXPECT_EQ(1, l.m()["ob"].as<int>());
  EXPECT_EQ(idOf(9), l.m()["id"].as<std::string>());
  std::string f = t.start();
  EXPECT_EQ(5, (uint8_t)f[2]);
  EXPECT_EQ(C::CH_BAD, t.c.retry(idOf(8), cidOf("22"), "", NULL));
  EXPECT_EQ(C::CH_NO_CHANNEL, t.c.retry(idOf(8), cidOf("99"), "x", NULL));
}

TEST(WebChannelOutbox, DroppingAConversationDropsItsMessages) {
  Rig t;
  t.c.add(idOf(1), cidOf("11"), "x", NULL);
  t.c.add(idOf(2), cidOf("22"), "y", NULL);
  t.c.dropConversation(cidOf("11"));
  EXPECT_TRUE(t.msg(idOf(1)) == NULL);
  EXPECT_NE((C::OutMsg*)NULL, t.msg(idOf(2)));
}

// ---------------------------------------------------------------- the file

TEST(WebChannelOutbox, FileRoundTripResumesListening) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "pass it on", NULL);
  t.start();
  t.answer();
  std::string pl = t.payload(idOf(1));
  t.p.advance(5000);
  std::string json = t.c.serialize();

  Rig u;
  u.p.mono = 5;   // the monotonic clock starts again
  u.p.wall = t.p.wall + 2000;
  ASSERT_TRUE(u.c.load(json));
  ASSERT_NE((C::OutMsg*)NULL, u.msg(idOf(1)));
  EXPECT_EQ(C::LISTEN, u.msg(idOf(1))->st);
  EXPECT_EQ(1u, u.msg(idOf(1))->sends);
  EXPECT_EQ(pl, u.msg(idOf(1))->expected);
  // 10 s of the 15 were left when it was saved, 2 more passed while the service was down
  u.p.advance(7999);
  u.c.tick();
  EXPECT_TRUE(u.p.q.empty());
  // a relay is recognised after the restart
  u.rx(groupPacket(pl, "\x5a"));
  EXPECT_EQ(1u, u.msg(idOf(1))->relays.size());
  u.p.advance(2);
  u.c.tick();
  EXPECT_TRUE(u.p.q.empty()) << "heard: not sent again";
  EXPECT_TRUE(u.msg(idOf(1)) == NULL);
}

TEST(WebChannelOutbox, FileRoundTripQueuedIsSentAgain) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.start();   // handed to the node, no answer yet
  Rig u;
  ASSERT_TRUE(u.c.load(t.c.serialize()));
  EXPECT_EQ(C::QUEUED, u.msg(idOf(1))->st);
  u.c.tick();
  EXPECT_EQ(1u, u.p.q.size());
}

TEST(WebChannelOutbox, FailedMessagesAreKeptForRetryThenForgotten) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.start();
  t.answer(false);
  Rig u;
  ASSERT_TRUE(u.c.load(t.c.serialize()));
  EXPECT_EQ(C::FAIL, u.msg(idOf(1))->st);
  u.p.advance(C::FAIL_KEEP_MS + 1);
  u.c.tick();
  EXPECT_TRUE(u.msg(idOf(1)) == NULL);
}

TEST(WebChannelOutbox, ReconcileTakesTheHistorysWordForFailure) {
  Rig t;
  t.c.add(idOf(1), cidOf(), "x", NULL);
  t.c.reconcile([](const std::string&, std::string& st) { st = "fail"; return true; });
  EXPECT_EQ(C::FAIL, t.msg(idOf(1))->st);
  size_t lines = t.p.lines.size();
  t.c.tick();
  EXPECT_EQ(lines, t.p.lines.size());
}

TEST(WebChannelOutbox, BadFileIsRefused) {
  Rig t;
  EXPECT_FALSE(t.c.load("not json"));
  EXPECT_FALSE(t.c.load("{\"v\":2,\"items\":[]}"));
  EXPECT_TRUE(t.c.load("{\"v\":1,\"items\":[{\"id\":\"zz\"}]}"));
  EXPECT_TRUE(t.c.items().empty());
}

TEST(WebChannelOutbox, SavesAtMostOncePerSecond) {
  Rig t;
  EXPECT_FALSE(t.c.takeSave());
  t.c.add(idOf(1), cidOf(), "x", NULL);
  EXPECT_TRUE(t.c.takeSave());
  t.c.add(idOf(2), cidOf(), "y", NULL);
  EXPECT_FALSE(t.c.takeSave());
  t.p.advance(1001);
  EXPECT_TRUE(t.c.takeSave());
}

// ---------------------------------------------------------------- the payload (with the native build's mock crypto: layout only)

TEST(WebChannelOutbox, PayloadLayout) {
  uint8_t secret[16];
  for (int i = 0; i < 16; i++) secret[i] = (uint8_t)i;
  // hash byte, 2-byte MAC, then the plain text padded to whole 16-byte blocks:
  // 4 (time) + 1 (type) + "Pi: " + "hello" = 14 bytes -> 1 block
  std::string a = C::expectedPayload(secret, 1764150000u, "Pi", "hello");
  EXPECT_EQ(1u + 2u + 16u, a.size());
  // 5 + 4 + 150 = 159 -> 10 blocks
  EXPECT_EQ(1u + 2u + 160u, C::expectedPayload(secret, 1, "Pi", std::string(150, 'x')).size());
  // the node cuts "name: text" at 160 bytes: a 31-byte name leaves 127 for the text
  std::string longname(31, 'n');
  // (uncut it would be 5 + 33 + 150 = 188 bytes, 12 blocks; cut, 5 + 33 + 127 = 165 bytes, 11 blocks)
  EXPECT_EQ(1u + 2u + 176u, C::expectedPayload(secret, 1, longname, std::string(150, 'x')).size());
  EXPECT_EQ(1u + 2u + 176u, C::expectedPayload(secret, 1, longname, std::string(127, 'x')).size());
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
