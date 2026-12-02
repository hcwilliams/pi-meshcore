// Unit tests for the web companion's direct-message outbox and its history rules
// (src/helpers/linux/WebOutbox.cpp, WebHistory.cpp).
//
// Neither class has sockets or a clock: the test plays the node (it answers each command the
// outbox queues), the clock (it moves time forward) and the history file (it records the lines).
//
// Run: pio test -e native -f test_web_outbox

#include <gtest/gtest.h>

#include "helpers/linux/WebHistory.h"
#include "helpers/linux/WebOutbox.h"

#include <ArduinoJson.h>
#include <string>
#include <vector>

namespace {

typedef WebOutbox O;

enum { CMD_SEND_TXT = 2, CMD_RESET_PATH = 13, RC_OK = 0, RC_ERR = 1, RC_SENT = 6 };

struct Cmd { std::string frame; O::Port::DoneFn done; };

struct FakePort : O::Port {
  std::deque<Cmd> q;
  std::vector<std::string> lines;       // history lines as given (no "s")
  std::vector<std::string> paths;       // contacts whose route changed (hex)
  uint64_t mono = 1000000, wall = 1764150000000ULL;
  int tries = 4;
  bool accept = true;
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
  void pathChanged(const uint8_t key[32]) override {
    static const char d[] = "0123456789abcdef";
    std::string h; for (int i = 0; i < 4; i++) { h.push_back(d[key[i] >> 4]); h.push_back(d[key[i] & 15]); }
    paths.push_back(h);
  }
  int routeTries() override { return tries; }

  void advance(uint64_t ms) { mono += ms; wall += ms; }
};

std::string le32(uint32_t v) { std::string s; for (int i = 0; i < 4; i++) s.push_back((char)(v >> (8 * i))); return s; }
std::string sentReply(bool flood, uint32_t ack, uint32_t est) { return std::string(1, (char)RC_SENT) + std::string(1, (char)(flood ? 1 : 0)) + le32(ack) + le32(est); }
std::string errReply(int code) { return std::string("\x01", 1) + std::string(1, (char)code); }
std::string okReply() { return std::string(1, (char)RC_OK); }

std::string hex64(const char* two) { std::string s; for (int i = 0; i < 32; i++) s += two; return s; }
std::string cidOf(const char* two = "ab") { return "c:" + hex64(two); }
std::string idOf(int n) { char b[16]; snprintf(b, sizeof(b), "%012x", n); return b; }

// the last history line, parsed
struct Line {
  JsonDocument d;
  explicit Line(const std::string& s) { deserializeJson(d, s); }
  JsonVariant m() { return d["m"]; }
  std::string st() { return d["m"]["st"].as<std::string>(); }
};

struct Rig {
  FakePort p;
  O o;
  Rig() : o(p) {}

  Line last() { return Line(p.lines.back()); }

  // let the outbox start a try and hand back the command it queued (and answer a RESET_PATH before it)
  std::string startTry(bool* reset = NULL) {
    o.tick();
    if (p.q.empty()) return "";
    bool did = false;
    if ((uint8_t)p.q.front().frame[0] == CMD_RESET_PATH) {
      Cmd c = p.q.front(); p.q.pop_front();
      c.done(std::vector<std::string>(1, okReply()));
      did = true;
    }
    if (reset) *reset = did;
    return p.q.empty() ? "" : p.q.front().frame;
  }
  void answer(const std::string& reply) {
    Cmd c = p.q.front(); p.q.pop_front();
    std::vector<std::string> r;
    if (!reply.empty()) r.push_back(reply);
    c.done(r);
  }
  // one whole try: start, answer SENT
  bool tryOnce(bool flood, uint32_t ack, uint32_t est = 2000, bool* reset = NULL) {
    std::string f = startTry(reset);
    if (f.empty()) return false;
    answer(sentReply(flood, ack, est));
    return true;
  }
  O::OutMsg* msg(const std::string& id) { for (auto& m : const_cast<std::deque<O::OutMsg>&>(o.items())) if (m.id == id) return &m; return NULL; }
  O::Status add(int n, const std::string& text = "hello", const std::string& cid = "") {
    return o.add(idOf(n), cid.empty() ? cidOf() : cid, text, NULL);
  }
  // let a wait run out
  void expire() {
    for (auto& m : o.items()) if (m.st == O::SENT) { p.advance(m.due_ms > p.mono ? m.due_ms - p.mono : 0); break; }
    o.tick();
  }
};

// packets as LOG_RX_DATA carries them
std::string ackPacket(uint32_t code, uint8_t route = 2, const std::string& path = "") {
  std::string s;
  s.push_back((char)((3 << 2) | route));
  if (route == 0 || route == 3) s += std::string(4, '\x01');
  s.push_back((char)path.size());
  s += path;
  return s + le32(code);
}
std::string multiAck(uint32_t code) {
  std::string s;
  s.push_back((char)((10 << 2) | 2));
  s.push_back(0);
  s.push_back((char)((1 << 4) | 3));
  return s + le32(code) + std::string(2, 'x');
}
void rx(O& o, const std::string& pkt) { o.onRxPacket((const uint8_t*)pkt.data(), pkt.size()); }

}  // namespace

// ---------------------------------------------------------------- the state table

TEST(WebOutbox, NewMessageIsQueuedAndWritten) {
  Rig t;
  uint32_t s = 0;
  ASSERT_EQ(O::OUT_OK, t.o.add(idOf(1), cidOf(), "hello", &s));
  EXPECT_EQ(101u, s);
  ASSERT_EQ(1u, t.p.lines.size());
  Line l(t.p.lines[0]);
  EXPECT_EQ(cidOf(), l.d["c"].as<std::string>());
  EXPECT_EQ("sending", l.st());
  EXPECT_EQ(0, l.m()["attempt"].as<int>());
  EXPECT_EQ(1, l.m()["ob"].as<int>());
  EXPECT_EQ("o", l.m()["d"].as<std::string>());
  EXPECT_EQ(1764150000u, l.m()["ts"].as<uint32_t>());
  EXPECT_TRUE(l.m()["flood"].isNull());
  EXPECT_TRUE(l.m()["ack"].isNull());
  EXPECT_TRUE(l.m()["err"].isNull());
  EXPECT_EQ(O::QUEUED, t.msg(idOf(1))->st);
}

TEST(WebOutbox, QueuedToSendingSendsTheTextCommand) {
  Rig t;
  t.add(1, "hi there", cidOf("cd"));
  std::string f = t.startTry();
  ASSERT_EQ(1 + 1 + 1 + 4 + 6 + 8u, f.size());
  EXPECT_EQ(CMD_SEND_TXT, (uint8_t)f[0]);
  EXPECT_EQ(0, f[1]);   // plain text
  EXPECT_EQ(0, f[2]);   // attempt
  EXPECT_EQ(le32(1764150000u), f.substr(3, 4));
  EXPECT_EQ(std::string(6, '\xcd'), f.substr(7, 6));
  EXPECT_EQ("hi there", f.substr(13));
  EXPECT_EQ(O::SENDING, t.msg(idOf(1))->st);
  EXPECT_EQ(1u, t.p.lines.size()) << "no line until the node answers";
}

TEST(WebOutbox, SendingToSentOnARouteTry) {
  Rig t;
  t.add(1);
  ASSERT_TRUE(t.tryOnce(false, 0x12345678, 3000));
  O::OutMsg* m = t.msg(idOf(1));
  EXPECT_EQ(O::SENT, m->st);
  EXPECT_EQ(0, m->flood);
  EXPECT_EQ(1, m->on_route);
  EXPECT_EQ(0x12345678u, m->ack);
  Line l = t.last();
  EXPECT_EQ("sent", l.st());
  EXPECT_FALSE(l.m()["flood"].as<bool>());
  EXPECT_EQ(1, l.m()["onRoute"].as<int>());
  EXPECT_TRUE(l.m()["floods"].isNull());
  EXPECT_EQ(0x12345678u, l.m()["ack"].as<uint32_t>());
  ASSERT_EQ(1u, t.o.ring().size());
  EXPECT_EQ(0x12345678u, t.o.ring()[0]);
}

TEST(WebOutbox, SendingToSentOnAFlood) {
  Rig t;
  t.add(1);
  ASSERT_TRUE(t.tryOnce(true, 77));
  Line l = t.last();
  EXPECT_TRUE(l.m()["flood"].as<bool>());
  EXPECT_EQ(1, l.m()["floods"].as<int>());
  EXPECT_TRUE(l.m()["onRoute"].isNull());
}

TEST(WebOutbox, SendingToFailOnErrorReplies) {
  struct Case { std::string reply; const char* err; };
  Case cases[] = {
    { errReply(2), "Contact is not known to the node" },
    { errReply(3), "The node refused the message" },
    { "", "The node refused the message" },                       // no reply at all
    { std::string(1, (char)RC_SENT), "The node refused the message" },   // a SENT too short to read
  };
  for (auto& c : cases) {
    Rig t;
    t.add(1);
    t.startTry();
    t.answer(c.reply);
    EXPECT_EQ(O::FAIL, t.msg(idOf(1))->st);
    Line l = t.last();
    EXPECT_EQ("fail", l.st());
    EXPECT_EQ(std::string(c.err), l.m()["err"].as<std::string>());
    EXPECT_FALSE(t.msg(idOf(1))->slot);
    t.o.tick();
    EXPECT_TRUE(t.p.q.empty()) << "no further tries";
  }
}

TEST(WebOutbox, RouteWaitIsEstimatePlusOneSecond) {
  Rig t;
  t.add(1);
  t.tryOnce(false, 5, 3000);
  t.p.advance(3999);
  t.o.tick();
  EXPECT_EQ(O::SENT, t.msg(idOf(1))->st);
  t.p.advance(1);
  t.o.tick();
  EXPECT_NE(O::SENT, t.msg(idOf(1))->st);
}

TEST(WebOutbox, FloodWaitIsAtLeastTwentySeconds) {
  Rig t;
  t.add(1);
  t.tryOnce(true, 5, 3000);   // 4 s by the estimate
  t.p.advance(19999);
  t.o.tick();
  EXPECT_EQ(O::SENT, t.msg(idOf(1))->st);
  t.p.advance(1);
  t.o.tick();
  EXPECT_EQ(O::SENDING, t.msg(idOf(1))->st) << "over: the next try is handed to the node in the same pass";

  Rig u;   // a long estimate wins over the minimum
  u.add(1);
  u.tryOnce(true, 6, 30000);
  u.p.advance(30999);
  u.o.tick();
  EXPECT_EQ(O::SENT, u.msg(idOf(1))->st);
  u.p.advance(1);
  u.o.tick();
  EXPECT_EQ(O::SENDING, u.msg(idOf(1))->st);
}

TEST(WebOutbox, TimeoutWithMoreWritesSendingAndKeepsItsPlace) {
  Rig t;
  t.add(1);
  t.tryOnce(false, 5);
  t.expire();
  O::OutMsg* m = t.msg(idOf(1));
  EXPECT_EQ(O::SENDING, m->st) << "queued for a moment, then handed to the node";
  EXPECT_EQ(1, m->attempt);
  EXPECT_TRUE(m->slot);
  Line l = t.last();
  EXPECT_EQ("sending", l.st());
  EXPECT_EQ(1, l.m()["attempt"].as<int>());
  ASSERT_EQ(1u, t.p.q.size());
  EXPECT_EQ(1, t.p.q.front().frame[2]) << "attempt 1 in the command";
}

// ---- the 'more' formula, by route-tries setting
//
// A contact with a stored route: tries along it until the setting says it is broken, then it is
// removed (RESET_PATH) and floods follow. The harness answers a try as a flood once the route has
// been reset, as the node does.

struct RunResult { int route = 0, flood = 0, resets = 0; bool failed = false; };

RunResult runUntilFail(Rig& t, bool has_route, int guard = 40) {
  RunResult r;
  bool route_known = has_route;
  uint32_t code = 1000;
  for (int i = 0; i < guard; i++) {
    bool reset = false;
    t.o.tick();
    if (t.p.q.empty()) { t.expire(); continue; }
    std::string f = t.startTry(&reset);
    if (reset) { r.resets++; route_known = false; }
    if (f.empty()) { t.expire(); continue; }
    bool flood = !route_known;
    if (flood) r.flood++; else r.route++;
    t.answer(sentReply(flood, ++code, 2000));
    t.expire();
    O::OutMsg* m = t.msg(idOf(1));
    if (m->st == O::FAIL) { r.failed = true; return r; }
  }
  return r;
}

TEST(WebOutbox, RouteTriesFourThenResetThenTwoFloods) {
  Rig t; t.p.tries = 4;
  t.add(1);
  RunResult r = runUntilFail(t, true);
  EXPECT_TRUE(r.failed);
  EXPECT_EQ(4, r.route); EXPECT_EQ(1, r.resets); EXPECT_EQ(2, r.flood);
  EXPECT_TRUE(t.msg(idOf(1))->purged);
  Line l = t.last();
  EXPECT_EQ("fail", l.st());
  EXPECT_TRUE(l.m()["err"].isNull()) << "no err: the page says 'not delivered' and the route note";
  EXPECT_EQ(1, l.m()["purged"].as<int>());
  ASSERT_EQ(1u, t.p.paths.size()) << "the page is told the route changed";
  EXPECT_EQ("abababab", t.p.paths[0]);
}

TEST(WebOutbox, RouteTriesThreeFiveAndZero) {
  { Rig t; t.p.tries = 3; t.add(1); RunResult r = runUntilFail(t, true);
    EXPECT_TRUE(r.failed); EXPECT_EQ(3, r.route); EXPECT_EQ(1, r.resets); EXPECT_EQ(2, r.flood); }
  { Rig t; t.p.tries = 5; t.add(1); RunResult r = runUntilFail(t, true);
    EXPECT_TRUE(r.failed); EXPECT_EQ(5, r.route); EXPECT_EQ(1, r.resets); EXPECT_EQ(2, r.flood); }
  { Rig t; t.p.tries = 0; t.add(1); RunResult r = runUntilFail(t, true);   // keep the route: three tries, no reset, no flood
    EXPECT_TRUE(r.failed); EXPECT_EQ(3, r.route); EXPECT_EQ(0, r.resets); EXPECT_EQ(0, r.flood);
    EXPECT_FALSE(t.msg(idOf(1))->purged); EXPECT_TRUE(t.p.paths.empty()); }
}

TEST(WebOutbox, NoStoredRouteMeansThreeFloods) {
  Rig t; t.p.tries = 4;
  t.add(1);
  RunResult r = runUntilFail(t, false);
  EXPECT_TRUE(r.failed);
  EXPECT_EQ(0, r.route); EXPECT_EQ(0, r.resets); EXPECT_EQ(3, r.flood);
}

TEST(WebOutbox, TheSettingIsReadWhenATryStarts) {
  Rig t; t.p.tries = 5;
  t.add(1);
  t.tryOnce(false, 1);
  EXPECT_EQ(5u, (unsigned)t.msg(idOf(1))->allowed);
  t.p.tries = 3;         // changed while a wait runs: applies to the next try
  t.expire();            // try 2 starts (route, 1 so far)
  EXPECT_EQ(3u, (unsigned)t.msg(idOf(1))->allowed);
  t.answer(sentReply(false, 2, 1000));
  t.expire();            // try 3 (2 so far)
  t.answer(sentReply(false, 3, 1000));
  EXPECT_TRUE(t.p.paths.empty());
  t.expire();            // 3 along the route with 3 allowed: the route is removed before the fourth
  ASSERT_EQ(1u, t.p.q.size());
  EXPECT_EQ(CMD_RESET_PATH, (uint8_t)t.p.q.front().frame[0]);
}

TEST(WebOutbox, ResetComesBeforeTheTextAndIsNotWaitedFor) {
  Rig t; t.p.tries = 3;
  t.add(1);
  for (int i = 0; i < 3; i++) { t.tryOnce(false, 10 + i); t.expire(); }
  t.o.tick();
  ASSERT_EQ(1u, t.p.q.size());
  EXPECT_EQ(CMD_RESET_PATH, (uint8_t)t.p.q.front().frame[0]);
  EXPECT_EQ(33u, t.p.q.front().frame.size());
  EXPECT_TRUE(t.p.paths.empty()) << "told once the node has done it";
  Cmd c = t.p.q.front(); t.p.q.pop_front();
  c.done(std::vector<std::string>());   // even no reply does not stop the try
  EXPECT_EQ(1u, t.p.paths.size());
  ASSERT_EQ(1u, t.p.q.size());
  EXPECT_EQ(CMD_SEND_TXT, (uint8_t)t.p.q.front().frame[0]);
}

TEST(WebOutbox, TheTryCapEndsAMessage) {
  // 16 tries is more than the rules ever allow (at most 7), so make a message that has used 15 already
  Rig a;
  a.add(1);
  a.tryOnce(false, 5);
  std::string json = a.o.serialize();
  JsonDocument d; deserializeJson(d, json);
  d["items"][0]["attempt"] = 15;
  d["items"][0]["on_route"] = 1;
  d["items"][0]["allowed"] = 4;
  std::string patched; serializeJson(d, patched);
  Rig t;
  ASSERT_TRUE(t.o.load(patched));
  t.p.advance(60000);
  t.o.tick();   // its wait ended while the service was down
  EXPECT_EQ(O::FAIL, t.msg(idOf(1))->st);
  EXPECT_EQ(15, t.msg(idOf(1))->attempt);
}

// ---- confirmations

TEST(WebOutbox, ConfirmationOfTheCurrentTry) {
  Rig t;
  t.add(1);
  t.tryOnce(false, 500);
  t.p.advance(1200);
  t.o.onSendConfirmed(500, 1234);
  O::OutMsg* m = t.msg(idOf(1));
  EXPECT_EQ(O::OK, m->st);
  EXPECT_FALSE(m->slot);
  Line l = t.last();
  EXPECT_EQ("ok", l.st());
  EXPECT_EQ(1234u, l.m()["trip"].as<uint32_t>());
  EXPECT_TRUE(l.m()["late"].isNull());
  EXPECT_TRUE(l.m()["err"].isNull());
}

TEST(WebOutbox, ConfirmationOfAnEarlierTryIsLate) {
  Rig t;
  t.add(1);
  t.tryOnce(false, 500); t.expire();
  t.tryOnce(false, 501);
  t.o.onSendConfirmed(500, 900);
  EXPECT_EQ(O::OK, t.msg(idOf(1))->st);
  EXPECT_EQ(1, t.last().m()["late"].as<int>());
}

TEST(WebOutbox, ConfirmationWhileBetweenTriesIsNotLateForTheLatestCode) {
  Rig t;
  t.add(1);
  t.tryOnce(false, 500); t.expire();   // try 2 is being handed over, ack still 500
  t.o.onSendConfirmed(500, 900);
  EXPECT_EQ(O::OK, t.msg(idOf(1))->st);
  EXPECT_TRUE(t.last().m()["late"].isNull());
  t.answer(sentReply(false, 501, 1000));   // the node did take try 2 meanwhile
  size_t n = t.p.lines.size();
  t.expire();
  t.o.tick();
  EXPECT_TRUE(t.p.q.empty()) << "no further try";
  EXPECT_EQ(n, t.p.lines.size());
}

TEST(WebOutbox, ConfirmationAfterFailIsLate) {
  Rig t; t.p.tries = 0;
  t.add(1);
  RunResult r = runUntilFail(t, true);
  ASSERT_TRUE(r.failed);
  t.o.onSendConfirmed(1003, 4000);   // the code of the last try
  EXPECT_EQ(O::OK, t.msg(idOf(1))->st);
  Line l = t.last();
  EXPECT_EQ(1, l.m()["late"].as<int>());
  EXPECT_TRUE(l.m()["err"].isNull());
}

TEST(WebOutbox, ConfirmationAfterCancelOkAndUnknownAndDuplicate) {
  Rig t;
  t.add(1);
  t.tryOnce(false, 500);
  EXPECT_EQ(O::OUT_OK, t.o.cancel(idOf(1)));
  size_t n = t.p.lines.size();
  t.o.onSendConfirmed(999, 1);   // not ours
  EXPECT_EQ(n, t.p.lines.size());
  t.o.onSendConfirmed(500, 800);
  EXPECT_EQ(O::OK, t.msg(idOf(1))->st);
  EXPECT_EQ(1, t.last().m()["late"].as<int>());
  EXPECT_TRUE(t.last().m()["err"].isNull());
  n = t.p.lines.size();
  t.o.onSendConfirmed(500, 800);   // multi-acks, snoop plus push
  EXPECT_EQ(n, t.p.lines.size());
}

TEST(WebOutbox, ConfirmationWhileTheTextCommandIsStillInFlight) {
  Rig t;
  t.add(1);
  t.tryOnce(false, 500); t.expire();
  t.startTry();                       // try 2 handed over, not answered yet
  t.o.onSendConfirmed(500, 800);      // try 1's ack arrives now
  EXPECT_EQ(O::OK, t.msg(idOf(1))->st);
  size_t n = t.p.lines.size();
  t.answer(sentReply(false, 501, 1000));   // try 2 had already gone out
  EXPECT_EQ(O::OK, t.msg(idOf(1))->st);
  EXPECT_EQ(n, t.p.lines.size()) << "nothing more is written";
  EXPECT_EQ(501u, t.o.ring().back());
  t.o.onSendConfirmed(501, 5);        // still matchable, ignored as the message is done
  EXPECT_EQ(n, t.p.lines.size());
}

TEST(WebOutbox, CancelInEveryLiveState) {
  { Rig t; t.add(1);   // QUEUED
    EXPECT_EQ(O::OUT_OK, t.o.cancel(idOf(1)));
    EXPECT_EQ(O::FAIL, t.msg(idOf(1))->st);
    Line l = t.last(); EXPECT_EQ("fail", l.st()); EXPECT_EQ("Cancelled", l.m()["err"].as<std::string>());
    t.o.tick(); EXPECT_TRUE(t.p.q.empty()); }
  { Rig t; t.add(1); t.startTry();   // SENDING
    EXPECT_EQ(O::OUT_OK, t.o.cancel(idOf(1)));
    t.answer(sentReply(false, 9, 1000));
    EXPECT_EQ(O::FAIL, t.msg(idOf(1))->st);
    EXPECT_EQ(9u, t.o.ring().back()) << "the node has the code anyway";
    t.o.tick(); EXPECT_TRUE(t.p.q.empty()); }
  { Rig t; t.add(1); t.tryOnce(false, 9);   // SENT
    EXPECT_EQ(O::OUT_OK, t.o.cancel(idOf(1)));
    EXPECT_EQ("fail", t.last().st());
    t.expire(); t.o.tick(); EXPECT_TRUE(t.p.q.empty()) << "no try after the wait"; }
}

TEST(WebOutbox, CancelOfFinishedOrUnknown) {
  Rig t;
  t.add(1); t.tryOnce(false, 9); t.o.onSendConfirmed(9, 1);
  EXPECT_EQ(O::OUT_CONFLICT, t.o.cancel(idOf(1)));
  t.add(2); t.o.cancel(idOf(2));
  EXPECT_EQ(O::OUT_CONFLICT, t.o.cancel(idOf(2)));
  EXPECT_EQ(O::OUT_NOT_FOUND, t.o.cancel(idOf(3)));
}

TEST(WebOutbox, RetryRestartsAFailedMessage) {
  Rig t; t.p.tries = 0;
  t.add(1);
  runUntilFail(t, true);
  O::OutMsg* m = t.msg(idOf(1));
  ASSERT_EQ(O::FAIL, m->st);
  t.p.advance(5000);
  uint32_t s = 0;
  EXPECT_EQ(O::OUT_OK, t.o.retry(idOf(1), "", "", &s));
  EXPECT_GT(s, 0u);
  m = t.msg(idOf(1));
  EXPECT_EQ(O::QUEUED, m->st);
  EXPECT_EQ(0, m->attempt);
  EXPECT_EQ(-1, m->flood);
  EXPECT_EQ(0, m->on_route);
  EXPECT_FALSE(m->purged);
  EXPECT_FALSE(m->late);
  EXPECT_TRUE(m->err.empty());
  EXPECT_EQ((uint32_t)(t.p.wall / 1000), m->ts) << "a new ts, from the clock now";
  EXPECT_NE(1764150000u, m->ts);
  Line l = t.last();
  EXPECT_EQ("sending", l.st());
  EXPECT_TRUE(l.m()["purged"].isNull());
  EXPECT_TRUE(l.m()["flood"].isNull());
  // the old codes still count
  t.o.onSendConfirmed(1001, 3000);
  EXPECT_EQ(O::OK, t.msg(idOf(1))->st);
  EXPECT_EQ(1, t.last().m()["late"].as<int>()) << "not the latest try's code";
}

TEST(WebOutbox, RetryOnlyFromFailAndAdoptsPageEraMessages) {
  Rig t;
  t.add(1);
  EXPECT_EQ(O::OUT_CONFLICT, t.o.retry(idOf(1), "", "", NULL)) << "still going";
  EXPECT_EQ(O::OUT_NOT_FOUND, t.o.retry(idOf(2), "", "", NULL));
  EXPECT_EQ(O::OUT_BAD, t.o.retry(idOf(2), "c:zz", "x", NULL));
  EXPECT_EQ(O::OUT_OK, t.o.retry(idOf(2), cidOf("cd"), "from the page", NULL));
  O::OutMsg* m = t.msg(idOf(2));
  ASSERT_TRUE(m != NULL);
  EXPECT_EQ(O::QUEUED, m->st);
  EXPECT_EQ("from the page", m->text);
  EXPECT_EQ(1, t.last().m()["ob"].as<int>());
  // a message that is OK is not retried
  t.add(3); t.tryOnce(false, 3); t.tryOnce(false, 3);
}

TEST(WebOutbox, RetryGoesToTheBackOfTheLine) {
  Rig t; t.p.tries = 0;
  t.add(1); runUntilFail(t, true);
  t.add(2, "second", cidOf("cd"));
  ASSERT_EQ(O::OUT_OK, t.o.retry(idOf(1), "", "", NULL));
  EXPECT_EQ(idOf(2), t.o.items().front().id);
  EXPECT_EQ(idOf(1), t.o.items().back().id);
}

TEST(WebOutbox, FinishedMessagesAreForgottenAfterTenMinutes) {
  Rig t;
  t.add(1); t.tryOnce(false, 9); t.o.onSendConfirmed(9, 1);
  t.p.advance(O::LATE_WINDOW_MS - 1);
  t.o.tick();
  EXPECT_TRUE(t.o.known(idOf(1)));
  t.p.advance(1);
  t.o.tick();
  EXPECT_FALSE(t.o.known(idOf(1)));
  t.o.onSendConfirmed(9, 1);   // nothing left to confirm
  EXPECT_EQ(O::OUT_OK, t.add(1)) << "the id is free again here (the history decides about duplicates)";
}

TEST(WebOutbox, FailedMessageIsForgottenAfterTenMinutesToo) {
  Rig t; t.p.tries = 0;
  t.add(1); runUntilFail(t, true);
  t.p.advance(O::LATE_WINDOW_MS);
  t.o.tick();
  EXPECT_FALSE(t.o.known(idOf(1)));
}

TEST(WebOutbox, ADeletedConversationDropsItsMessagesSilently) {
  Rig t;
  t.add(1, "a", cidOf("ab")); t.add(2, "b", cidOf("cd"));
  t.tryOnce(false, 9);
  size_t n = t.p.lines.size();
  t.o.dropConversation(cidOf("ab"));
  EXPECT_FALSE(t.o.known(idOf(1)));
  EXPECT_TRUE(t.o.known(idOf(2)));
  EXPECT_EQ(n, t.p.lines.size());
  t.o.onSendConfirmed(9, 1);   // its code is gone
  EXPECT_EQ(n, t.p.lines.size());
}

TEST(WebOutbox, DuplicateAndBadSubmissions) {
  Rig t;
  EXPECT_EQ(O::OUT_OK, t.add(1));
  EXPECT_EQ(O::OUT_DUP, t.add(1, "again"));
  EXPECT_EQ(1u, t.p.lines.size());
  EXPECT_EQ(O::OUT_BAD, t.o.add("ABCDEF012345", cidOf(), "x", NULL));
  EXPECT_EQ(O::OUT_BAD, t.o.add("abc", cidOf(), "x", NULL));
  EXPECT_EQ(O::OUT_BAD, t.o.add(idOf(2), "ch:" + std::string(32, 'a'), "x", NULL));
  EXPECT_EQ(O::OUT_BAD, t.o.add(idOf(2), "c:" + std::string(63, 'a'), "x", NULL));
  EXPECT_EQ(O::OUT_BAD, t.o.add(idOf(2), cidOf(), "", NULL));
  EXPECT_EQ(O::OUT_BAD, t.o.add(idOf(2), cidOf(), std::string(151, 'x'), NULL));
  EXPECT_EQ(O::OUT_OK, t.o.add(idOf(2), cidOf(), std::string(150, 'x'), NULL));
  EXPECT_EQ(O::OUT_BAD, t.o.add(idOf(3), cidOf(), std::string("a\0b", 3), NULL));
}

// ---- limits

TEST(WebOutbox, FourLiveMessagesAtATimeInSubmissionOrder) {
  Rig t;
  for (int i = 1; i <= 6; i++) t.add(i, "m" + std::to_string(i));
  for (int i = 1; i <= 4; i++) ASSERT_TRUE(t.tryOnce(false, 100 + i)) << i;
  t.o.tick();
  EXPECT_TRUE(t.p.q.empty()) << "a fifth waits";
  EXPECT_EQ(4u, t.o.liveCount());
  EXPECT_EQ(O::QUEUED, t.msg(idOf(5))->st);
  t.o.onSendConfirmed(101, 10);   // a slot frees up: the oldest waiting message starts, not the newest
  ASSERT_TRUE(t.tryOnce(false, 105));
  EXPECT_EQ(O::SENT, t.msg(idOf(5))->st);
  EXPECT_EQ(O::QUEUED, t.msg(idOf(6))->st);
}

TEST(WebOutbox, AMessageKeepsItsSlotBetweenTries) {
  Rig t;
  for (int i = 1; i <= 5; i++) t.add(i);
  for (int i = 1; i <= 4; i++) t.tryOnce(false, 100 + i);
  t.expire();   // the first wait ends: message 1 is next, and message 5 must not slip in front of it
  O::OutMsg* m1 = t.msg(idOf(1));
  EXPECT_EQ(O::SENDING, m1->st);
  EXPECT_TRUE(m1->slot);
  t.answer(sentReply(false, 110, 2000));
  EXPECT_EQ(O::SENT, t.msg(idOf(1))->st);
  EXPECT_EQ(1, t.msg(idOf(1))->attempt);
  EXPECT_EQ(O::QUEUED, t.msg(idOf(5))->st);
}

TEST(WebOutbox, FiftyActiveMessagesAtMost) {
  Rig t;
  for (int i = 1; i <= 50; i++) ASSERT_EQ(O::OUT_OK, t.add(i)) << i;
  EXPECT_EQ(O::OUT_FULL, t.add(51));
  t.o.cancel(idOf(1));
  EXPECT_EQ(O::OUT_OK, t.add(51)) << "a finished one no longer counts";
  EXPECT_EQ(O::OUT_FULL, t.add(52));
  EXPECT_EQ(O::OUT_NOT_FOUND, t.o.retry(idOf(99), "", "", NULL));
  EXPECT_EQ(O::OUT_FULL, t.o.retry(idOf(99), cidOf(), "adopt", NULL));
}

// ---- the node's table of expected acks

TEST(WebOutbox, RingKeepsTheLastEightCodes) {
  Rig t;
  for (uint32_t c = 1; c <= 10; c++) t.o.noteForeignCode(c);
  t.o.noteForeignCode(0);   // not stored by the node
  ASSERT_EQ(8u, t.o.ring().size());
  EXPECT_EQ(3u, t.o.ring().front());
  EXPECT_EQ(10u, t.o.ring().back());
}

TEST(WebOutbox, RingBlocksATryThatWouldEvictTheCodeOfAMessageStillWaiting) {
  Rig t;
  t.add(1);
  t.tryOnce(false, 500);               // ring: 500
  for (uint32_t c = 1; c <= 7; c++) t.o.noteForeignCode(c);   // full, 500 the oldest
  ASSERT_EQ(8u, t.o.ring().size());
  t.add(2, "second");
  t.o.tick();
  EXPECT_TRUE(t.p.q.empty()) << "held back";
  EXPECT_EQ(O::QUEUED, t.msg(idOf(2))->st);
  t.o.tick();
  EXPECT_TRUE(t.p.q.empty()) << "and checked again, without a sleep";
  t.o.onSendConfirmed(500, 100);       // the waiting message is done
  ASSERT_TRUE(t.tryOnce(false, 600));
  EXPECT_EQ(600u, t.o.ring().back());
  EXPECT_EQ(1u, t.o.ring().front()) << "500 was the one pushed out";
}

TEST(WebOutbox, RingDoesNotBlockWhenTheOldestIsNotAWaitingMessagesCurrentCode) {
  Rig t;
  t.add(1);
  t.tryOnce(false, 500);
  t.expire();
  t.tryOnce(false, 501);               // 500 is old now, 501 the current code
  for (uint32_t c = 1; c <= 6; c++) t.o.noteForeignCode(c);   // 500 oldest, 8 entries
  ASSERT_EQ(8u, t.o.ring().size());
  ASSERT_EQ(500u, t.o.ring().front());
  t.add(2, "second");
  EXPECT_TRUE(t.tryOnce(false, 700)) << "500 can go: its message waits on 501";
}

TEST(WebOutbox, RingBelowEightNeverBlocks) {
  Rig t;
  t.add(1); t.tryOnce(false, 500);
  for (uint32_t c = 1; c <= 6; c++) t.o.noteForeignCode(c);
  ASSERT_EQ(7u, t.o.ring().size());
  t.add(2);
  EXPECT_TRUE(t.tryOnce(false, 700));
}

TEST(WebOutbox, OneTryAtATimeSoTheRingIsTrue) {
  Rig t;
  t.add(1); t.add(2);
  t.o.tick();
  ASSERT_EQ(1u, t.p.q.size());
  t.o.tick();
  EXPECT_EQ(1u, t.p.q.size()) << "the second waits for the first to be answered";
  t.answer(sentReply(false, 1, 1000));
  t.o.tick();
  EXPECT_EQ(1u, t.p.q.size());
}

// ---- snooped acknowledgements

TEST(WebOutbox, AckPacketConfirms) {
  Rig t;
  t.add(1);
  t.tryOnce(false, 0xAABBCCDD);
  t.p.advance(2500);
  rx(t.o, ackPacket(0xAABBCCDD, 2, "\x11\x22"));
  EXPECT_EQ(O::OK, t.msg(idOf(1))->st);
  EXPECT_EQ(2500u, t.last().m()["trip"].as<uint32_t>()) << "trip time from our own clock";
}

TEST(WebOutbox, AckPacketWithTransportCodesAndMultipartAck) {
  { Rig t; t.add(1); t.tryOnce(true, 42); rx(t.o, ackPacket(42, 0));
    EXPECT_EQ(O::OK, t.msg(idOf(1))->st); }
  { Rig t; t.add(1); t.tryOnce(true, 42); rx(t.o, ackPacket(42, 3, "\x01"));
    EXPECT_EQ(O::OK, t.msg(idOf(1))->st); }
  { Rig t; t.add(1); t.tryOnce(true, 43); rx(t.o, multiAck(43));
    EXPECT_EQ(O::OK, t.msg(idOf(1))->st); }
}

TEST(WebOutbox, OtherPacketsAndShortOnesAreIgnored) {
  Rig t;
  t.add(1); t.tryOnce(true, 44);
  size_t n = t.p.lines.size();
  std::string text = ackPacket(44); text[0] = (char)((2 << 2) | 2);   // type 2, not an ack
  rx(t.o, text);
  std::string multi = multiAck(44); multi[2] = (char)((1 << 4) | 4);  // multipart, but not of the ack kind
  rx(t.o, multi);
  rx(t.o, ackPacket(44).substr(0, 5));   // cut short
  rx(t.o, std::string("\x0e", 1));
  rx(t.o, "");
  rx(t.o, ackPacket(45));   // a code nobody is waiting for
  EXPECT_EQ(n, t.p.lines.size());
  EXPECT_EQ(O::SENT, t.msg(idOf(1))->st);
}

TEST(WebOutbox, AckForAnEarlierCodeStillCountsAfterTheRingMovedOn) {
  Rig t;
  t.add(1);
  t.tryOnce(false, 500); t.expire();
  t.tryOnce(false, 501);
  for (uint32_t c = 1; c <= 8; c++) t.o.noteForeignCode(c);   // 500 and 501 both pushed out of the table
  rx(t.o, ackPacket(500));
  EXPECT_EQ(O::OK, t.msg(idOf(1))->st);
  EXPECT_EQ(1, t.last().m()["late"].as<int>());
}

TEST(WebOutbox, OnlySixtyCodesOfFinishedMessagesAreKept) {
  Rig t;
  uint32_t code = 1;
  for (int i = 1; i <= 70; i++) {
    t.add(i, "m" + std::to_string(i));
    ASSERT_TRUE(t.tryOnce(false, code++)) << i;
    t.o.cancel(idOf(i));   // over, its code stays matchable for now
  }
  // codes 1..10 were pushed out, 11..70 remain
  size_t n = t.p.lines.size();
  t.o.onSendConfirmed(5, 1);
  EXPECT_EQ(n, t.p.lines.size());
  t.o.onSendConfirmed(11, 1);
  EXPECT_EQ(n + 1, t.p.lines.size());
}

// ---- the file

TEST(WebOutbox, RoundTrip) {
  Rig t; t.p.tries = 5;
  t.add(1, "first \"quoted\" ünïcode");
  t.tryOnce(false, 500, 4000);
  t.add(2, "second", cidOf("cd"));
  t.add(3, "third", cidOf("ef"));
  t.tryOnce(true, 600, 2000);
  t.o.onSendConfirmed(600, 1500);
  t.o.cancel(idOf(3));
  t.add(4, "fourth", cidOf("12"));
  std::string json = t.o.serialize();

  JsonDocument d;
  ASSERT_EQ(DeserializationError::Ok, deserializeJson(d, json));
  EXPECT_EQ(1, d["v"].as<int>());
  EXPECT_EQ(4u, d["items"].size());
  EXPECT_EQ("dm", d["items"][0]["kind"].as<std::string>());

  Rig u; u.p.mono = 77; u.p.wall = t.p.wall;
  ASSERT_TRUE(u.o.load(json));
  ASSERT_EQ(4u, u.o.items().size());
  O::OutMsg* a = u.msg(idOf(1));
  EXPECT_EQ(O::SENT, a->st);
  EXPECT_EQ("first \"quoted\" ünïcode", a->text);
  EXPECT_EQ(500u, a->ack);
  EXPECT_EQ(1, a->on_route);
  EXPECT_EQ(0, a->flood);
  EXPECT_EQ(5u, (unsigned)a->allowed);
  EXPECT_EQ(5000u, u.msg(idOf(1))->due_ms - u.p.mono);
  EXPECT_EQ(O::OK, u.msg(idOf(2))->st);
  EXPECT_EQ(600u, u.msg(idOf(2))->ack);
  EXPECT_EQ(1, u.msg(idOf(2))->floods);
  EXPECT_EQ(1500u, u.msg(idOf(2))->trip);
  EXPECT_EQ(O::QUEUED, u.msg(idOf(4))->st);
  EXPECT_EQ(O::FAIL, u.msg(idOf(3))->st);
  EXPECT_TRUE(u.msg(idOf(3))->cancelled);
  EXPECT_EQ("Cancelled", u.msg(idOf(3))->err);
  EXPECT_TRUE(u.o.ring().empty()) << "the node restarted too";
  // the codes of the loaded messages can be matched (by snooping: the push needs the node's table)
  rx(u.o, ackPacket(500));
  EXPECT_EQ(O::OK, u.msg(idOf(1))->st);
  // a second round trip changes nothing
  Rig v; v.p.wall = u.p.wall; v.p.mono = u.p.mono;
  Rig w; w.p.wall = v.p.wall; w.p.mono = v.p.mono;
  ASSERT_TRUE(v.o.load(u.o.serialize()));
  EXPECT_EQ(u.o.serialize(), v.o.serialize());
}

TEST(WebOutbox, SaveAtMostOncePerSecond) {
  Rig t;
  EXPECT_FALSE(t.o.takeSave()) << "nothing changed";
  t.add(1);
  EXPECT_TRUE(t.o.takeSave());
  EXPECT_FALSE(t.o.takeSave());
  t.add(2);
  EXPECT_FALSE(t.o.takeSave()) << "too soon";
  t.p.advance(999);
  EXPECT_FALSE(t.o.takeSave());
  t.p.advance(1);
  EXPECT_TRUE(t.o.takeSave());
  t.add(3);
  t.p.advance(5000);
  EXPECT_TRUE(t.o.takeSave());
  t.o.saveFailed();
  t.p.advance(1000);
  EXPECT_TRUE(t.o.takeSave()) << "a failed write is tried again";
}

TEST(WebOutbox, RecoverySentWithItsWaitStillRunning) {
  Rig a;
  a.add(1); a.tryOnce(false, 500, 9000);   // 10 s wait
  a.p.advance(4000);
  std::string json = a.o.serialize();
  Rig t; t.p.wall = a.p.wall + 2000; t.p.mono = 5;   // 2 s down
  ASSERT_TRUE(t.o.load(json));
  t.o.tick();
  EXPECT_EQ(O::SENT, t.msg(idOf(1))->st);
  t.p.advance(3999);
  t.o.tick();
  EXPECT_EQ(O::SENT, t.msg(idOf(1))->st) << "6 s of the 10 were over, 4 s remain";
  t.p.advance(1);
  t.o.tick();
  EXPECT_EQ(O::SENDING, t.msg(idOf(1))->st);
}

TEST(WebOutbox, RecoverySentWhoseWaitEndedWhileDown) {
  Rig a;
  a.add(1); a.tryOnce(false, 500, 1000);
  std::string json = a.o.serialize();
  Rig t; t.p.wall = a.p.wall + 60000; t.p.mono = 5;
  ASSERT_TRUE(t.o.load(json));
  t.o.tick();   // handled as a timeout at once, and the next try goes out
  EXPECT_EQ(O::SENDING, t.msg(idOf(1))->st);
  EXPECT_EQ(1, t.msg(idOf(1))->attempt);
  EXPECT_EQ("sending", t.last().st());
  ASSERT_EQ(1u, t.p.q.size());
  EXPECT_EQ(1, t.p.q.front().frame[2]);
}

TEST(WebOutbox, RecoveryWithAClockThatStepped) {
  Rig a;
  a.add(1); a.tryOnce(false, 500, 1000);   // 2 s wait
  std::string json = a.o.serialize();
  { Rig t; t.p.wall = a.p.wall - 3600000ULL; t.p.mono = 5;   // an hour back
    ASSERT_TRUE(t.o.load(json));
    t.p.advance(2000);
    t.o.tick();
    EXPECT_NE(O::SENT, t.msg(idOf(1))->st) << "never waits longer than the wait itself"; }
  { Rig t; t.p.wall = a.p.wall + 36000000ULL; t.p.mono = 5;   // ten hours on
    ASSERT_TRUE(t.o.load(json));
    t.o.tick();
    EXPECT_NE(O::SENT, t.msg(idOf(1))->st) << "an overdue wait is simply over: no huge or negative number"; }
  { // the clock steps while running: waits use the monotonic clock only
    Rig t; t.add(1); t.tryOnce(false, 500, 1000);
    t.p.wall -= 3600000ULL;
    t.p.mono += 1500;
    t.o.tick();
    EXPECT_EQ(O::SENT, t.msg(idOf(1))->st);
    t.p.mono += 500;
    t.o.tick();
    EXPECT_NE(O::SENT, t.msg(idOf(1))->st); }
}

TEST(WebOutbox, RecoveryOfSendingAndQueued) {
  Rig a;
  a.add(1); a.startTry();   // SENDING, never answered
  a.add(2);
  std::string json = a.o.serialize();
  Rig t; t.p.wall = a.p.wall; t.p.mono = 5;
  ASSERT_TRUE(t.o.load(json));
  EXPECT_EQ(O::QUEUED, t.msg(idOf(1))->st);
  EXPECT_EQ(O::QUEUED, t.msg(idOf(2))->st);
  std::string f = t.startTry();   // the first goes again, with the same attempt and time
  ASSERT_FALSE(f.empty());
  EXPECT_EQ(0, f[2]);
  EXPECT_EQ(le32(1764150000u), f.substr(3, 4));
}

TEST(WebOutbox, RecoveryOfFinishedMessagesKeepsTheLateWindow) {
  Rig a;
  a.add(1); a.tryOnce(false, 500); a.o.onSendConfirmed(500, 1);
  a.add(2); a.o.cancel(idOf(2));
  a.p.advance(5 * 60 * 1000);
  std::string json = a.o.serialize();
  { Rig t; t.p.wall = a.p.wall + 60000; t.p.mono = 100000;
    ASSERT_TRUE(t.o.load(json));
    EXPECT_EQ(O::OK, t.msg(idOf(1))->st);
    EXPECT_EQ(O::FAIL, t.msg(idOf(2))->st);
    t.p.advance(4 * 60 * 1000 - 1);
    t.o.tick();
    EXPECT_TRUE(t.o.known(idOf(1))) << "6 of 10 minutes gone";
    t.p.advance(1);
    t.o.tick();
    EXPECT_FALSE(t.o.known(idOf(1)));
    EXPECT_FALSE(t.o.known(idOf(2))); }
  { Rig t; t.p.wall = a.p.wall + 6 * 60 * 1000; t.p.mono = 100000;   // down for six minutes: window over
    ASSERT_TRUE(t.o.load(json));
    EXPECT_FALSE(t.o.known(idOf(1))); }
}

TEST(WebOutbox, LateAckAfterRecoveryIsRecorded) {
  Rig a; a.p.tries = 0;
  a.add(1); runUntilFail(a, true);
  std::string json = a.o.serialize();
  Rig t; t.p.wall = a.p.wall; t.p.mono = 5;
  ASSERT_TRUE(t.o.load(json));
  rx(t.o, ackPacket(1002));
  EXPECT_EQ(O::OK, t.msg(idOf(1))->st);
  EXPECT_EQ(1, t.last().m()["late"].as<int>());
}

TEST(WebOutbox, UnreadableFileKeepsWhatIsThere) {
  Rig t;
  t.add(1);
  EXPECT_FALSE(t.o.load("not json"));
  EXPECT_FALSE(t.o.load("{\"v\":2,\"items\":[]}"));
  EXPECT_FALSE(t.o.load("{\"v\":1}"));
  EXPECT_EQ(1u, t.o.items().size());
  EXPECT_TRUE(t.o.load("{\"v\":1,\"items\":[{\"id\":\"bad\"},{\"id\":\"" + idOf(7) + "\",\"cid\":\"" + cidOf() + "\",\"t\":\"x\",\"st\":\"fail\",\"final\":0}]}"));
  EXPECT_EQ(0u, t.o.items().size()) << "entries that make no sense are skipped, and a long-finished one is dropped";
}

TEST(WebOutbox, ReconcileClosesWhatTheHistoryAlreadyShowsAsOver) {
  Rig a;
  a.add(1); a.tryOnce(false, 500);
  a.add(2); a.tryOnce(false, 501);
  a.add(3); a.tryOnce(false, 502);
  std::string json = a.o.serialize();
  Rig t; t.p.wall = a.p.wall; t.p.mono = 5;
  ASSERT_TRUE(t.o.load(json));
  size_t n = t.p.lines.size();
  t.o.reconcile([&](const std::string& id, std::string& st) {
    if (id == idOf(1)) { st = "ok"; return true; }       // delivered; the file was written a moment too late to say so
    if (id == idOf(2)) { st = "fail"; return true; }
    return false;                                       // the history knows nothing of the third
  });
  EXPECT_EQ(O::OK, t.msg(idOf(1))->st);
  EXPECT_EQ(O::FAIL, t.msg(idOf(2))->st);
  EXPECT_EQ(O::SENT, t.msg(idOf(3))->st);
  EXPECT_EQ(n, t.p.lines.size()) << "no new lines: the history has them";
  t.p.advance(60000);
  t.o.tick();   // the waits of the first two are not acted on
  EXPECT_EQ(O::OK, t.msg(idOf(1))->st);
  EXPECT_EQ(O::FAIL, t.msg(idOf(2))->st);
  rx(t.o, ackPacket(501));
  EXPECT_EQ(O::OK, t.msg(idOf(2))->st) << "and a late ack for the failed one is still taken";
}

TEST(WebOutbox, DescribeListsItemsAndRing) {
  Rig t;
  t.add(1); t.tryOnce(false, 500, 2000);
  JsonDocument d;
  ASSERT_EQ(DeserializationError::Ok, deserializeJson(d, t.o.describe()));
  EXPECT_EQ("sent", d["items"][0]["st"].as<std::string>());
  EXPECT_EQ(3000u, d["items"][0]["due_in_ms"].as<uint32_t>());
  EXPECT_EQ(500u, d["ring"][0].as<uint32_t>());
}

TEST(WebOutbox, FullQueueFailsATryInsteadOfWedging) {
  Rig t;
  t.add(1);
  t.p.accept = false;
  t.o.tick();
  EXPECT_EQ(O::FAIL, t.msg(idOf(1))->st);
  t.p.accept = true;
  t.add(2);
  EXPECT_TRUE(t.tryOnce(false, 5)) << "and the next message is not blocked";
}

// ---------------------------------------------------------------- the history rules

TEST(WebHistory, ScanFindsTheHighestSequenceAndOwnedMessages) {
  WebHistory h;
  h.scan("{\"c\":\"c:1\",\"m\":{\"id\":\"aaaaaaaaaaaa\",\"d\":\"o\",\"st\":\"ok\"}}\n"   // from before numbering
         "{\"s\":7,\"c\":\"c:1\",\"m\":{\"id\":\"bbbbbbbbbbbb\",\"ob\":1,\"st\":\"sending\"}}\n"
         "{\"s\":12,\"c\":\"\",\"seq\":1}\n"
         "{\"s\":9,\"c\":\"c:2\",\"fav\":1}\n"
         "not json\n");
  EXPECT_EQ(12u, h.seq());
  EXPECT_TRUE(h.owned("bbbbbbbbbbbb"));
  EXPECT_FALSE(h.owned("aaaaaaaaaaaa"));
}

TEST(WebHistory, PageLinesAreNumberedInFront) {
  WebHistory h;
  h.scan("{\"s\":40,\"c\":\"\",\"seq\":1}\n");
  WebHistory::Accepted a = h.accept("{\"c\":\"c:1\",\"m\":{\"id\":\"cccccccccccc\",\"d\":\"i\"}}\n{\"c\":\"c:1\",\"fav\":1}\n\n{}\n");
  EXPECT_EQ(3u, a.accepted);
  EXPECT_EQ(0u, a.skipped);
  EXPECT_EQ(43u, a.last_seq);
  EXPECT_EQ("{\"s\":41,\"c\":\"c:1\",\"m\":{\"id\":\"cccccccccccc\",\"d\":\"i\"}}\n{\"s\":42,\"c\":\"c:1\",\"fav\":1}\n{\"s\":43}\n", a.text);
  EXPECT_EQ(43u, h.seq());
}

TEST(WebHistory, BadJsonAndForeignNumbersAreSkipped) {
  WebHistory h;
  WebHistory::Accepted a = h.accept("{\"c\":\"c:1\",\"fav\":1}\n{broken\n[1,2]\n\"text\"\n{\"s\":5,\"c\":\"c:1\",\"fav\":1}\n");
  EXPECT_EQ(1u, a.accepted);
  EXPECT_EQ(4u, a.skipped);
  EXPECT_EQ(1u, h.seq());
}

TEST(WebHistory, PageCannotTouchMessagesTheServiceOwns) {
  WebHistory h;
  uint32_t s;
  h.stamp("{\"c\":\"c:1\",\"m\":{\"id\":\"dddddddddddd\",\"ob\":1,\"st\":\"sent\"}}", &s);
  EXPECT_EQ(1u, s);
  EXPECT_TRUE(h.owned("dddddddddddd"));
  WebHistory::Accepted a = h.accept(
    "{\"c\":\"c:1\",\"m\":{\"id\":\"dddddddddddd\",\"st\":\"fail\"}}\n"                 // an owned id
    "{\"c\":\"c:1\",\"m\":{\"id\":\"eeeeeeeeeeee\",\"ob\":1,\"st\":\"ok\"}}\n"          // claims to be owned
    "{\"c\":\"c:1\",\"m\":{\"id\":\"ffffffffffff\",\"d\":\"o\",\"st\":\"sent\"}}\n");   // the page's own
  EXPECT_EQ(1u, a.accepted);
  EXPECT_EQ(2u, a.skipped);
  EXPECT_NE(std::string::npos, a.text.find("ffffffffffff"));
}

TEST(WebHistory, DelLineIsReported) {
  WebHistory h;
  WebHistory::Accepted a = h.accept("{\"c\":\"c:9\",\"del\":1}\n{\"c\":\"c:8\",\"fav\":0}\n");
  ASSERT_EQ(1u, a.deleted.size());
  EXPECT_EQ("c:9", a.deleted[0]);
  EXPECT_EQ(2u, a.accepted);
}

TEST(WebHistory, ReplacementKeepsTheCounterAndItsOwnMessages) {
  WebHistory h;
  h.scan("{\"s\":55,\"c\":\"\",\"seq\":1}\n");
  unsigned skipped = 9;
  std::string r = h.replacement("{\"c\":\"c:1\",\"m\":{\"id\":\"aaaaaaaaaaaa\",\"ob\":1,\"st\":\"ok\"}}\nbad\n{\"c\":\"c:1\",\"fav\":1}\n", &skipped);
  EXPECT_EQ(1u, skipped);
  EXPECT_EQ("{\"s\":55,\"c\":\"\",\"seq\":1}\n{\"c\":\"c:1\",\"m\":{\"id\":\"aaaaaaaaaaaa\",\"ob\":1,\"st\":\"ok\"}}\n{\"c\":\"c:1\",\"fav\":1}\n", r);
  EXPECT_EQ(55u, h.seq());
  EXPECT_TRUE(h.owned("aaaaaaaaaaaa"));
  WebHistory h2;
  h2.scan(r);
  EXPECT_EQ(55u, h2.seq()) << "the counter survives a restart";
}

TEST(WebHistory, OrphansAreClosedAtStartup) {
  WebHistory h;
  h.scan(
    "{\"s\":1,\"c\":\"c:1\",\"m\":{\"id\":\"aaaaaaaaaaaa\",\"ob\":1,\"st\":\"sending\"}}\n"   // never left: fails
    "{\"s\":2,\"c\":\"c:1\",\"m\":{\"id\":\"bbbbbbbbbbbb\",\"ob\":1,\"st\":\"sent\"}}\n"      // went out: unknown
    "{\"s\":3,\"c\":\"c:1\",\"m\":{\"id\":\"cccccccccccc\",\"ob\":1,\"st\":\"sent\"}}\n"      // still in the outbox
    "{\"s\":4,\"c\":\"c:1\",\"m\":{\"id\":\"dddddddddddd\",\"ob\":1,\"st\":\"sent\"}}\n"
    "{\"s\":5,\"c\":\"c:1\",\"m\":{\"id\":\"dddddddddddd\",\"ob\":1,\"st\":\"ok\"}}\n"        // finished
    "{\"s\":6,\"c\":\"c:2\",\"m\":{\"id\":\"eeeeeeeeeeee\",\"ob\":1,\"st\":\"sent\"}}\n"
    "{\"s\":7,\"c\":\"c:2\",\"del\":1}\n"                                                       // conversation forgotten
    "{\"s\":8,\"c\":\"c:3\",\"m\":{\"id\":\"ffffffffffff\",\"st\":\"sent\"}}\n");               // a page-era message: not ours
  unsigned n = 0;
  std::string out = h.closeOrphans([](const std::string& id) { return id == "cccccccccccc"; }, &n);
  EXPECT_EQ(2u, n);
  EXPECT_EQ(
    "{\"s\":9,\"c\":\"c:1\",\"m\":{\"id\":\"aaaaaaaaaaaa\",\"ob\":1,\"st\":\"fail\",\"err\":\"Not sent: the node restarted\"}}\n"
    "{\"s\":10,\"c\":\"c:1\",\"m\":{\"id\":\"bbbbbbbbbbbb\",\"ob\":1,\"st\":\"unknown\",\"err\":null}}\n", out);
  EXPECT_EQ(10u, h.seq());
  EXPECT_EQ("", h.closeOrphans([](const std::string& id) { return id == "cccccccccccc"; })) << "closed once";
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
