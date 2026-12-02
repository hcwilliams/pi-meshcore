// Unit tests for what the web companion's service does with the node and with received messages
// (src/helpers/linux/WebIncoming.cpp: WebNodeCache and WebIncoming).
//
// There are no sockets and no clock: the test plays the node (it answers each command the service
// queues), the clock (it moves time forward) and the history file (it records the lines).
//
// Run: pio test -e native -f test_web_incoming

#include <gtest/gtest.h>

#include "helpers/linux/WebIncoming.h"

#include <ArduinoJson.h>
#include <map>
#include <string>
#include <vector>

namespace {

struct Cmd { std::string frame; WebNodePort::DoneFn done; };

struct FakePort : WebNodePort {
  std::deque<Cmd> q;
  std::vector<std::string> lines;
  std::vector<std::string> paths_changed;
  std::map<std::string, std::string> path_recs;   // frame -> record
  uint64_t mono = 1000000, wall = 1764150000000ULL;
  bool accept = true;
  int ids = 0;
  std::vector<std::string> logs;

  bool enqueue(const std::string& frame, DoneFn done) override {
    if (!accept) return false;
    Cmd c; c.frame = frame; c.done = done;
    q.push_back(c);
    return true;
  }
  uint64_t nowMs() override { return mono; }
  uint64_t wallMs() override { return wall; }
  uint32_t history(const std::string& line) override { lines.push_back(line); return (uint32_t)lines.size(); }
  void pathChanged(const uint8_t key[32]) override {
    static const char d[] = "0123456789abcdef";
    std::string h; for (int i = 0; i < 2; i++) { h.push_back(d[key[i] >> 4]); h.push_back(d[key[i] & 15]); }
    paths_changed.push_back(h);
  }
  bool takePath(const std::string& frame, std::string& rec) override {
    auto it = path_recs.find(frame);
    if (it == path_recs.end()) return false;
    rec = it->second;
    path_recs.erase(it);
    return true;
  }
  std::string newId() override { char b[16]; snprintf(b, sizeof(b), "%012x", ++ids); return b; }
  void log(const std::string& l) override { logs.push_back(l); }
  void advance(uint64_t ms) { mono += ms; wall += ms; }
};

std::string le32(uint32_t v) { std::string s; for (int i = 0; i < 4; i++) s.push_back((char)(v >> (8 * i))); return s; }
std::string keyOf(uint8_t b) { return std::string(32, (char)b); }
std::string hexOfKey(uint8_t b) { static const char d[] = "0123456789abcdef"; std::string s; for (int i = 0; i < 32; i++) { s.push_back(d[b >> 4]); s.push_back(d[b & 15]); } return s; }

// CONTACT as the node writes it
std::string contactFrame(uint8_t code, uint8_t key, uint8_t type, const std::string& name, uint8_t path_len = 0xFF, const std::string& path = "") {
  std::string f(148, '\0');
  f[0] = (char)code;
  for (int i = 0; i < 32; i++) f[1 + i] = (char)key;
  f[33] = (char)type;
  f[35] = (char)path_len;
  for (size_t i = 0; i < path.size() && i < 64; i++) f[36 + i] = path[i];
  for (size_t i = 0; i < name.size() && i < 31; i++) f[100 + i] = name[i];
  return f;
}
std::string channelInfo(uint8_t idx, const std::string& name, uint8_t secret) {
  std::string f(50, '\0');
  f[0] = 18; f[1] = (char)idx;
  for (size_t i = 0; i < name.size() && i < 31; i++) f[2 + i] = name[i];
  for (int i = 0; i < 16; i++) f[34 + i] = (char)secret;
  return f;
}
std::string selfInfo(const std::string& name) { std::string f(58, '\0'); f[0] = 5; return f + name; }
std::string deviceInfo(uint8_t max_channels) { std::string f(20, '\0'); f[0] = 13; f[1] = 9; f[3] = (char)max_channels; return f; }
std::string errReply(int code = 2) { return std::string("\x01", 1) + std::string(1, (char)code); }
std::string okReply() { return std::string(1, '\0'); }

// message frames
std::string contactMsg(uint8_t key, uint8_t path_len, uint8_t txt_type, uint32_t ts, const std::string& text, bool v3 = true, int snr4 = 25, const std::string& author = "") {
  std::string f;
  if (v3) { f.push_back(16); f.push_back((char)snr4); f.push_back(0); f.push_back(0); } else f.push_back(7);
  f += std::string(6, (char)key);
  f.push_back((char)path_len);
  f.push_back((char)txt_type);
  f += le32(ts);
  f += author;
  return f + text;
}
std::string chanMsg(uint8_t idx, uint8_t path_len, uint32_t ts, const std::string& text, bool v3 = true, int snr4 = -12) {
  std::string f;
  if (v3) { f.push_back(17); f.push_back((char)snr4); f.push_back(0); f.push_back(0); } else f.push_back(8);
  f.push_back((char)idx);
  f.push_back((char)path_len);
  f.push_back(0);
  return f + le32(ts) + text;
}
std::string pathRec(uint8_t path_len, const std::string& bytes) { std::string r; r.push_back((char)0xF0); r.push_back((char)path_len); return r + bytes; }

struct Line {
  JsonDocument d;
  explicit Line(const std::string& s) { deserializeJson(d, s); }
  JsonVariant m() { return d["m"]; }
  std::string c() { return d["c"].as<std::string>(); }
};

const uint8_t B = 0xB1, R1 = 0x11, R2 = 0x22, ROOM = 0x33;

struct Rig {
  FakePort p;
  WebNodeCache cache;
  WebIncoming in;
  Rig() : cache(p), in(p, cache) {}

  void answer(const std::string& reply) {
    if (p.q.empty()) { ADD_FAILURE() << "no command is waiting for an answer"; return; }
    Cmd c = p.q.front(); p.q.pop_front();
    std::vector<std::string> r;
    if (!reply.empty()) r.push_back(reply);
    c.done(r);
  }
  std::string front() { return p.q.empty() ? "" : p.q.front().frame; }
  Line last() { return Line(p.lines.empty() ? std::string("{}") : p.lines.back()); }   // no line at all: an empty one, so a test fails instead of crashing

  // the whole start-up: device query, name, 3 channels (the middle one empty), the contact list
  void bringUp(const std::string& name = "Pi") {
    cache.tick();                                           // DEVICE_QUERY
    ASSERT_EQ(std::string("\x16\x03", 2), front());
    answer(deviceInfo(3));
    ASSERT_EQ(1, (uint8_t)front()[0]);                      // APP_START
    answer(selfInfo(name));
    ASSERT_EQ(std::string("\x1f\x00", 2), front());
    answer(channelInfo(0, "Public", 0xA1));
    ASSERT_EQ(std::string("\x1f\x01", 2), front());
    answer(errReply());
    ASSERT_EQ(std::string("\x1f\x02", 2), front());
    answer(channelInfo(2, "Hash", 0xA2));
    ASSERT_EQ(std::string("\x04", 1), front());             // GET_CONTACTS
    answer(std::string("\x02\x00\x00\x00\x00", 5));
    cache.onStreamFrame(contactFrame(3, B, 1, "Bee"));
    cache.onStreamFrame(contactFrame(3, R1, 2, "Rep1"));
    cache.onStreamFrame(contactFrame(3, R2, 2, "Rep2"));
    cache.onStreamFrame(contactFrame(3, ROOM, 3, ""));
    cache.onStreamFrame(std::string("\x04\x00\x00\x00\x00", 5));
    ASSERT_TRUE(cache.ready());
    ASSERT_TRUE(p.q.empty());
  }
  void up() { bringUp(); in.start(); }
};

std::string hex(const std::string& b) { static const char d[] = "0123456789abcdef"; std::string s; for (unsigned char c : b) { s.push_back(d[c >> 4]); s.push_back(d[c & 15]); } return s; }

}  // namespace

// ================================================================ the cache

TEST(WebNodeCache, StartUpReadsDeviceNameChannelsAndContacts) {
  Rig t;
  EXPECT_FALSE(t.cache.ready());
  t.bringUp("Pi Node");
  std::string n;
  EXPECT_TRUE(t.cache.selfName(n));
  EXPECT_EQ("Pi Node", n);
  EXPECT_EQ(0, t.cache.channelIndex("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1"));
  EXPECT_EQ(-1, t.cache.channelIndex(std::string(32, '0')));
  EXPECT_EQ(2, t.cache.channelIndex("a2a2a2a2a2a2a2a2a2a2a2a2a2a2a2a2"));
  EXPECT_EQ(3u, t.cache.channelCount());
  ASSERT_NE((void*)NULL, (void*)t.cache.channel(1));
  EXPECT_TRUE(t.cache.channel(1)->name.empty());
  EXPECT_EQ(4u, t.cache.contactCount());
  std::string key;
  const WebNodeCache::Contact* c = t.cache.contactByPrefix("b1b1b1b1b1b1", &key);
  ASSERT_NE((void*)NULL, (void*)c);
  EXPECT_EQ("Bee", c->name);
  EXPECT_EQ(hexOfKey(B), key);
  EXPECT_TRUE(t.cache.contactByPrefix("b2", NULL) == NULL);
}

TEST(WebNodeCache, NameIsCutAt31Bytes) {
  Rig t;
  t.bringUp(std::string(40, 'n'));
  std::string n;
  t.cache.selfName(n);
  EXPECT_EQ(std::string(31, 'n'), n);
}

TEST(WebNodeCache, NotReadyUntilTheContactStreamEnds) {
  Rig t;
  t.cache.tick();
  t.answer(deviceInfo(0));
  t.answer(selfInfo("Pi"));
  ASSERT_EQ(std::string("\x04", 1), t.front());
  t.answer(std::string("\x02\x00\x00\x00\x00", 5));
  t.cache.onStreamFrame(contactFrame(3, B, 1, "Bee"));
  EXPECT_FALSE(t.cache.ready());
  EXPECT_TRUE(t.cache.contactByPrefix("b1", NULL) == NULL) << "not visible until the list is complete";
  t.cache.onStreamFrame(std::string("\x04\x00\x00\x00\x00", 5));
  EXPECT_TRUE(t.cache.ready());
  EXPECT_FALSE(t.cache.contactByPrefix("b1", NULL) == NULL);
}

TEST(WebNodeCache, AFailedStepStartsAgainAfterAWhile) {
  Rig t;
  t.cache.tick();
  Cmd stale = t.p.q.front();
  t.answer("");   // no reply
  EXPECT_FALSE(t.cache.ready());
  t.p.advance(4000);
  t.cache.tick();
  EXPECT_TRUE(t.p.q.empty());
  t.p.advance(1500);
  t.bringUp();    // starts again by itself
  // an answer to the first try, arriving now, is ignored
  stale.done(std::vector<std::string>(1, deviceInfo(9)));
  EXPECT_EQ(3u, t.cache.channelCount());
}

TEST(WebNodeCache, AnErrorInPlaceOfTheContactListStartsAgain) {
  Rig t;
  t.cache.tick();
  t.answer(deviceInfo(0));
  t.answer(selfInfo("Pi"));
  t.answer(errReply(4));   // BAD_STATE: someone else's stream is running
  EXPECT_FALSE(t.cache.ready());
  t.p.advance(5001);
  t.cache.tick();
  EXPECT_EQ(std::string("\x16\x03", 2), t.front());
}

TEST(WebNodeCache, NewAdvertAddsAContactAndDeletedRemovesIt) {
  Rig t;
  t.bringUp();
  std::string f = contactFrame(0x8A, 0x44, 2, "New repeater");
  t.cache.onPush((const uint8_t*)f.data(), f.size());
  std::string key;
  ASSERT_NE((void*)NULL, (void*)t.cache.contactByPrefix("4444", &key));
  EXPECT_EQ(2, t.cache.contactByPrefix("4444", NULL)->type);
  std::string del = std::string("\x8F", 1) + keyOf(0x44);
  t.cache.onPush((const uint8_t*)del.data(), del.size());
  EXPECT_TRUE(t.cache.contactByPrefix("4444", NULL) == NULL);
}

TEST(WebNodeCache, AdvertAndPathUpdatedLookTheContactUpAgain) {
  Rig t;
  t.bringUp();
  std::string f = std::string("\x80", 1) + keyOf(B);
  t.cache.onPush((const uint8_t*)f.data(), f.size());
  std::string g = std::string("\x81", 1) + keyOf(B);
  t.cache.onPush((const uint8_t*)g.data(), g.size());   // the same contact: asked once
  t.cache.tick();
  ASSERT_EQ(1u, t.p.q.size());
  EXPECT_EQ(std::string("\x1e", 1) + keyOf(B), t.front());
  t.answer(contactFrame(3, B, 1, "Bee renamed"));
  EXPECT_EQ("Bee renamed", t.cache.contactByPrefix("b1b1", NULL)->name);
  t.cache.tick();
  EXPECT_TRUE(t.p.q.empty());
  // one the node no longer has
  std::string h = std::string("\x80", 1) + keyOf(R1);
  t.cache.onPush((const uint8_t*)h.data(), h.size());
  t.cache.tick();
  t.answer(errReply());
  EXPECT_TRUE(t.cache.contactByPrefix("1111", NULL) == NULL);
}

TEST(WebNodeCache, PageCommandsThatSucceedChangeWhatIsKnown) {
  Rig t;
  t.bringUp();
  std::vector<std::string> ok(1, okReply()), err(1, errReply());
  t.cache.onPageCommand(std::string("\x08", 1) + "Renamed", err);
  std::string n; t.cache.selfName(n);
  EXPECT_EQ("Pi", n) << "an error changes nothing";
  t.cache.onPageCommand(std::string("\x08", 1) + "Renamed", ok);
  t.cache.selfName(n);
  EXPECT_EQ("Renamed", n);
  t.cache.onPageCommand(std::string("\x08", 1) + std::string(50, 'z'), ok);
  t.cache.selfName(n);
  EXPECT_EQ(std::string(31, 'z'), n);

  t.cache.onPageCommand(std::string("\x0f", 1) + keyOf(R2), ok);   // REMOVE_CONTACT
  EXPECT_TRUE(t.cache.contactByPrefix("2222", NULL) == NULL);

  t.cache.onPageCommand(std::string("\x09", 1) + keyOf(B) + "more", ok);   // ADD_UPDATE_CONTACT: looked at again
  t.cache.tick();
  EXPECT_EQ(std::string("\x1e", 1) + keyOf(B), t.front());
  t.answer(contactFrame(3, B, 2, "Bee now a repeater"));
  EXPECT_EQ(2, t.cache.contactByPrefix("b1b1", NULL)->type);

  std::string set = std::string("\x20\x02", 2) + std::string(48, 'x');   // SET_CHANNEL slot 2
  t.cache.onPageCommand(set, ok);
  t.cache.tick();
  EXPECT_EQ(std::string("\x1f\x02", 2), t.front());
  t.answer(channelInfo(2, "Renamed channel", 0xA3));
  EXPECT_EQ(2, t.cache.channelIndex("a3a3a3a3a3a3a3a3a3a3a3a3a3a3a3a3"));
  EXPECT_EQ(-1, t.cache.channelIndex("a2a2a2a2a2a2a2a2a2a2a2a2a2a2a2a2"));
  t.cache.onPageCommand(set, ok);
  t.cache.tick();
  t.answer(errReply());   // cleared
  EXPECT_EQ(-1, t.cache.channelIndex("a3a3a3a3a3a3a3a3a3a3a3a3a3a3a3a3"));
}

TEST(WebNodeCache, ImportAsksForTheWholeListSoonAndNotOftenerThanOncePerMinute) {
  Rig t;
  t.bringUp();
  std::vector<std::string> ok(1, okReply());
  t.cache.onPageCommand(std::string("\x12", 1) + "card", ok);   // IMPORT_CONTACT
  t.p.advance(4000);
  t.cache.tick();
  EXPECT_TRUE(t.p.q.empty());
  t.p.advance(1001);
  t.cache.tick();
  ASSERT_EQ(std::string("\x04", 1), t.front());
  t.answer(std::string("\x02\x00\x00\x00\x00", 5));
  t.cache.onStreamFrame(contactFrame(3, B, 1, "Bee"));
  EXPECT_TRUE(t.cache.contactByPrefix("1111", NULL) != NULL) << "the old list stays until the new one is complete";
  t.cache.onStreamFrame(std::string("\x04\x00\x00\x00\x00", 5));
  EXPECT_TRUE(t.cache.ready());
  EXPECT_TRUE(t.cache.contactByPrefix("1111", NULL) == NULL) << "only what the new list holds";
  EXPECT_EQ(1u, t.cache.contactCount());
  // asked again at once: waits for the minute
  t.cache.onPageCommand(std::string("\x12", 1) + "card", ok);
  t.p.advance(10000);
  t.cache.tick();
  EXPECT_TRUE(t.p.q.empty());
  t.p.advance(50000);
  t.cache.tick();
  EXPECT_EQ(std::string("\x04", 1), t.front());
}

TEST(WebNodeCache, ContactListCannotBeRefreshedWhileStillWorking) {
  Rig t;
  t.bringUp();
  t.cache.wantRefresh();
  t.p.advance(5001);
  t.cache.tick();
  ASSERT_EQ(1u, t.p.q.size());
  t.cache.wantRefresh();   // already running
  t.cache.tick();
  EXPECT_EQ(1u, t.p.q.size());
}

// ================================================================ text

TEST(WebIncomingText, DecodesLikeATextDecoder) {
  auto dec = [](const std::string& s) { return WebIncoming::decodeText((const uint8_t*)s.data(), s.size()); };
  EXPECT_EQ("plain", dec("plain"));
  EXPECT_EQ("h\xC3\xA9llo \xE2\x9C\x93 \xF0\x9F\x99\x82", dec("h\xC3\xA9llo \xE2\x9C\x93 \xF0\x9F\x99\x82"));
  EXPECT_EQ("a\xEF\xBF\xBD" "b", dec("a\xFF" "b"));
  EXPECT_EQ("a\xEF\xBF\xBD" "b", dec("a\x80" "b"));
  EXPECT_EQ("a\xEF\xBF\xBD" "b", dec("a\xC3" "b")) << "a lead byte cut short";
  EXPECT_EQ("\xEF\xBF\xBD" "A", dec("\xE2\x9C" "A")) << "two bytes of three: one replacement, and A survives";
  EXPECT_EQ("\xEF\xBF\xBD", dec("\xE2\x9C")) << "cut at the end";
  EXPECT_EQ("\xEF\xBF\xBD\xEF\xBF\xBD", dec("\xC0\xAF")) << "overlong";
  EXPECT_EQ("\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD", dec("\xED\xA0\x80")) << "a surrogate";
  EXPECT_EQ("x", dec("\xEF\xBB\xBF" "x")) << "a leading byte-order mark is dropped";
  EXPECT_EQ(std::string("a\0b", 3), dec(std::string("a\0b", 3)));
}

// ================================================================ filing

TEST(WebIncoming, ContactMessageIsFiled) {
  Rig t;
  t.up();
  EXPECT_TRUE(t.in.onMessageFrame(contactMsg(B, 0xFF, 0, 1764150123u, "hello Pi")));
  ASSERT_EQ(1u, t.p.lines.size());
  Line l = t.last();
  EXPECT_EQ("c:" + hexOfKey(B), l.c());
  EXPECT_EQ("000000000001", l.m()["id"].as<std::string>());
  EXPECT_EQ("i", l.m()["d"].as<std::string>());
  EXPECT_EQ("hello Pi", l.m()["t"].as<std::string>());
  EXPECT_EQ(1764150123u, l.m()["ts"].as<uint32_t>());
  EXPECT_FLOAT_EQ(6.25f, l.m()["snr"].as<float>());
  EXPECT_TRUE(l.m()["hops"].isNull()) << "0xFF: along a direct route";
  EXPECT_FALSE(l.m()["from"].is<const char*>());
  EXPECT_FALSE(l.m()["cli"].is<int>());
  EXPECT_FALSE(l.m()["path"].is<const char*>());
}

TEST(WebIncoming, OldFrameLayoutHasNoSnr) {
  Rig t;
  t.up();
  t.in.onMessageFrame(contactMsg(B, 0, 0, 5, "v1", false));
  EXPECT_TRUE(t.last().m()["snr"].isNull());
  EXPECT_EQ(0, t.last().m()["hops"].as<int>());
}

TEST(WebIncoming, NegativeSnr) {
  Rig t;
  t.up();
  t.in.onMessageFrame(contactMsg(B, 1, 0, 5, "weak", true, -22));
  EXPECT_FLOAT_EQ(-5.5f, t.last().m()["snr"].as<float>());
}

TEST(WebIncoming, PathOfAFloodedMessage) {
  Rig t;
  t.up();
  std::string f = contactMsg(B, 2, 0, 77, "via two");
  t.p.path_recs[f] = pathRec(2, "\x11\x22");
  t.in.onMessageFrame(f);
  Line l = t.last();
  EXPECT_EQ("1122", l.m()["path"].as<std::string>());
  EXPECT_EQ(1, l.m()["ps"].as<int>());
  EXPECT_EQ(2, l.m()["hops"].as<int>());
  EXPECT_TRUE(t.p.path_recs.empty()) << "taken";
}

TEST(WebIncoming, PathWithTwoByteTags) {
  Rig t;
  t.up();
  std::string f = contactMsg(B, 0x40 | 2, 0, 77, "wide tags");
  t.p.path_recs[f] = pathRec(0x42, std::string("\x11\x12\x21\x22", 4));
  t.in.onMessageFrame(f);
  Line l = t.last();
  EXPECT_EQ("11122122", l.m()["path"].as<std::string>());
  EXPECT_EQ(2, l.m()["ps"].as<int>());
  EXPECT_EQ(2, l.m()["hops"].as<int>());
}

TEST(WebIncoming, PathRecordForAnotherLengthIsNotUsed) {
  Rig t;
  t.up();
  std::string f = contactMsg(B, 2, 0, 77, "x");
  t.p.path_recs[f] = pathRec(3, "\x11\x22\x33");
  t.in.onMessageFrame(f);
  EXPECT_FALSE(t.last().m()["path"].is<const char*>());
  std::string g = contactMsg(B, 0xFF, 0, 78, "y");
  t.p.path_recs[g] = pathRec(0xFF, "");
  t.in.onMessageFrame(g);
  EXPECT_FALSE(t.last().m()["path"].is<const char*>());
}

TEST(WebIncoming, CommandReplyIsMarked) {
  Rig t;
  t.up();
  t.in.onMessageFrame(contactMsg(R1, 0, 1, 5, "v1.2.3"));
  EXPECT_EQ(1, t.last().m()["cli"].as<int>());
  EXPECT_EQ("c:" + hexOfKey(R1), t.last().c());
}

TEST(WebIncoming, RoomPostNamesItsAuthor) {
  Rig t;
  t.up();
  t.in.onMessageFrame(contactMsg(ROOM, 1, 2, 5, "a post", true, 4, std::string("\xB1\xB1\xB1\xB1", 4)));
  EXPECT_EQ("Bee", t.last().m()["from"].as<std::string>());
  EXPECT_EQ("a post", t.last().m()["t"].as<std::string>());
  t.in.onMessageFrame(contactMsg(ROOM, 1, 2, 6, "stranger", true, 4, std::string("\x99\x98\x97\x96", 4)));
  EXPECT_EQ("99989796", t.last().m()["from"].as<std::string>());
  // a contact with no name is named by the start of its key
  t.in.onMessageFrame(contactMsg(ROOM, 1, 2, 7, "from the room", true, 4, std::string("\x33\x33\x33\x33", 4)));
  EXPECT_EQ("33333333", t.last().m()["from"].as<std::string>());
}

TEST(WebIncoming, UnknownSenderIsFiledUnderItsPrefix) {
  Rig t;
  t.bringUp();
  t.in.onMessageFrame(contactMsg(0x77, 0xFF, 0, 5, "who?"));
  EXPECT_EQ("c:777777777777", t.last().c());
  t.p.advance(5001);
  t.cache.tick();   // the cache asks for its list again soon
  EXPECT_EQ(std::string("\x04", 1), t.front()) << "a lookup that missed asks for the whole list";
}

// The antenna(s) of a dual-antenna radio that heard the packet: record 0xF6, src (1 Yagi only, 2 both), main snr x4,
// Yagi snr x4, Yagi rssi, after the path part when there is one.
std::string rxRec(uint8_t src, int main_snr4, int yagi_snr4, int yagi_rssi) {
  std::string r;
  r.push_back((char)0xF6); r.push_back((char)src); r.push_back((char)main_snr4); r.push_back((char)yagi_snr4); r.push_back((char)yagi_rssi);
  return r;
}

TEST(WebIncoming, HeardByTheYagiOnlyIsRecordedWithItsFigures) {
  Rig t;
  t.up();
  std::string f = contactMsg(B, 0xFF, 0, 90, "yagi only direct", true, 26);   // the frame's snr is the Yagi's here
  t.p.path_recs[f] = rxRec(1, 26, 26, -97);
  t.in.onMessageFrame(f);
  Line l = t.last();
  EXPECT_EQ("y", l.m()["rx"].as<std::string>());
  EXPECT_FLOAT_EQ(6.5f, l.m()["snr"].as<float>());
  EXPECT_FLOAT_EQ(6.5f, l.m()["ysnr"].as<float>());
  EXPECT_EQ(-97, l.m()["yrssi"].as<int>());
  EXPECT_TRUE(l.m()["hops"].isNull());
}

TEST(WebIncoming, HeardByBothKeepsTheVerticalSnrAndAddsTheYagis) {
  Rig t;
  t.up();
  std::string f = chanMsg(0, 2, 91, "Bob: both heard it", true, 39);   // the frame carries the better one (the Yagi's)
  t.p.path_recs[f] = pathRec(2, "\x11\x22") + rxRec(2, -12, 39, -75);
  t.in.onMessageFrame(f);
  Line l = t.last();
  EXPECT_EQ("b", l.m()["rx"].as<std::string>());
  EXPECT_FLOAT_EQ(-3.0f, l.m()["snr"].as<float>()) << "the vertical antenna's";
  EXPECT_FLOAT_EQ(9.75f, l.m()["ysnr"].as<float>());
  EXPECT_EQ(-75, l.m()["yrssi"].as<int>());
  EXPECT_EQ("1122", l.m()["path"].as<std::string>()) << "the path part is still read when the record goes on";
  EXPECT_EQ(2, l.m()["hops"].as<int>());
}

TEST(WebIncoming, TwoByteTagPathFollowedByTheAntennaRecord) {
  Rig t;
  t.up();
  std::string f = contactMsg(B, 0x40 | 2, 0, 92, "wide + yagi");
  t.p.path_recs[f] = pathRec(0x42, std::string("\x11\x12\x21\x22", 4)) + rxRec(1, 0, 8, -100);
  t.in.onMessageFrame(f);
  EXPECT_EQ("11122122", t.last().m()["path"].as<std::string>());
  EXPECT_EQ("y", t.last().m()["rx"].as<std::string>());
}

TEST(WebIncoming, NoAntennaFieldsForVerticalOnlyOrWithoutARecord) {
  Rig t;
  t.up();
  std::string f = contactMsg(B, 1, 0, 93, "vertical");
  t.p.path_recs[f] = pathRec(1, "\x11");
  t.in.onMessageFrame(f);
  EXPECT_FALSE(t.last().m()["rx"].is<const char*>());
  EXPECT_TRUE(t.last().m()["ysnr"].isNull());
  std::string g = contactMsg(B, 0xFF, 0, 94, "no record");
  t.in.onMessageFrame(g);
  EXPECT_FALSE(t.last().m()["rx"].is<const char*>());
  std::string h = contactMsg(B, 0xFF, 0, 95, "src 0");
  t.p.path_recs[h] = rxRec(0, 5, 6, -7);
  t.in.onMessageFrame(h);
  EXPECT_FALSE(t.last().m()["rx"].is<const char*>());
  std::string cut = contactMsg(B, 0xFF, 0, 96, "cut short");
  t.p.path_recs[cut] = rxRec(1, 5, 6, -7).substr(0, 4);
  t.in.onMessageFrame(cut);
  EXPECT_FALSE(t.last().m()["rx"].is<const char*>());
}

TEST(WebIncoming, ChannelMessageIsFiledWithItsSender) {
  Rig t;
  t.up();
  t.in.onMessageFrame(chanMsg(0, 3, 1764150200u, "Alice: hi all"));
  Line l = t.last();
  EXPECT_EQ("ch:a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1", l.c());
  EXPECT_EQ("Alice", l.m()["from"].as<std::string>());
  EXPECT_EQ("hi all", l.m()["t"].as<std::string>());
  EXPECT_EQ(3, l.m()["hops"].as<int>());
  EXPECT_FLOAT_EQ(-3.0f, l.m()["snr"].as<float>());
  t.in.onMessageFrame(chanMsg(2, 0, 1764150201u, "no colon here", false));
  l = t.last();
  EXPECT_EQ("ch:a2a2a2a2a2a2a2a2a2a2a2a2a2a2a2a2", l.c());
  EXPECT_FALSE(l.m()["from"].is<const char*>());
  EXPECT_EQ("no colon here", l.m()["t"].as<std::string>());
  EXPECT_TRUE(l.m()["snr"].isNull());
  t.in.onMessageFrame(chanMsg(0, 0, 1764150202u, ": starts with a colon"));
  EXPECT_FALSE(t.last().m()["from"].is<const char*>());
  EXPECT_EQ(": starts with a colon", t.last().m()["t"].as<std::string>());
  t.in.onMessageFrame(chanMsg(0, 0, 1764150203u, "A: b: c"));
  EXPECT_EQ("A", t.last().m()["from"].as<std::string>());
  EXPECT_EQ("b: c", t.last().m()["t"].as<std::string>());
}

TEST(WebIncoming, ChannelMessageOfAnUnknownOrEmptySlotIsDropped) {
  Rig t;
  t.up();
  EXPECT_FALSE(t.in.onMessageFrame(chanMsg(1, 0, 5, "Al: empty slot")));
  EXPECT_FALSE(t.in.onMessageFrame(chanMsg(9, 0, 5, "Al: beyond the list")));
  EXPECT_TRUE(t.p.lines.empty());
}

TEST(WebIncoming, TextIsMadeValidUtf8) {
  Rig t;
  t.up();
  t.in.onMessageFrame(contactMsg(B, 0xFF, 0, 5, "bad \xFF byte"));
  EXPECT_EQ("bad \xEF\xBF\xBD byte", t.last().m()["t"].as<std::string>());
  t.in.onMessageFrame(contactMsg(B, 0xFF, 0, 6, std::string("nul\0inside", 10)));
  EXPECT_EQ(std::string("nul\0inside", 10), t.last().m()["t"].as<std::string>());
  t.in.onMessageFrame(contactMsg(B, 0xFF, 0, 7, "quote \" and \\ and \n newline"));
  EXPECT_EQ("quote \" and \\ and \n newline", t.last().m()["t"].as<std::string>());
}

TEST(WebIncoming, ShortFramesAreIgnored) {
  Rig t;
  t.up();
  EXPECT_FALSE(t.in.onMessageFrame(std::string("\x10\x01", 2)));
  EXPECT_FALSE(t.in.onMessageFrame(std::string("\x07\x01\x02", 3)));
  EXPECT_FALSE(t.in.onMessageFrame(std::string("\x08\x00", 2)));
  EXPECT_FALSE(t.in.onMessageFrame(std::string("\x0a", 1)));
  EXPECT_FALSE(t.in.onMessageFrame(""));
  EXPECT_TRUE(t.p.lines.empty());
}

// ---------------------------------------------------------------- duplicates

TEST(WebIncoming, TheSameMessageTwiceIsFiledOnce) {
  Rig t;
  t.up();
  EXPECT_TRUE(t.in.onMessageFrame(contactMsg(B, 0xFF, 0, 5, "again")));
  EXPECT_FALSE(t.in.onMessageFrame(contactMsg(B, 2, 0, 5, "again")));   // the sender retrying, by another way
  EXPECT_EQ(1u, t.p.lines.size());
  EXPECT_TRUE(t.in.onMessageFrame(contactMsg(B, 0xFF, 0, 6, "again")));    // another time
  EXPECT_TRUE(t.in.onMessageFrame(contactMsg(B, 0xFF, 0, 5, "again!")));   // another text
  EXPECT_TRUE(t.in.onMessageFrame(contactMsg(R1, 0xFF, 0, 5, "again")));   // another sender
  EXPECT_EQ(4u, t.p.lines.size());
}

TEST(WebIncoming, DuplicatesOfChannelMessagesAndTheirSenders) {
  Rig t;
  t.up();
  EXPECT_TRUE(t.in.onMessageFrame(chanMsg(0, 1, 5, "Al: hi")));
  EXPECT_FALSE(t.in.onMessageFrame(chanMsg(0, 2, 5, "Al: hi")));
  EXPECT_TRUE(t.in.onMessageFrame(chanMsg(0, 1, 5, "Bo: hi")));
  EXPECT_TRUE(t.in.onMessageFrame(chanMsg(2, 1, 5, "Al: hi")));   // another channel
}

TEST(WebIncoming, OnlyTheLast300PerConversationAreRemembered) {
  Rig t;
  t.up();
  for (uint32_t i = 0; i < 301; i++) t.in.onMessageFrame(contactMsg(B, 0xFF, 0, 1000 + i, "m"));
  EXPECT_EQ(301u, t.p.lines.size());
  EXPECT_TRUE(t.in.onMessageFrame(contactMsg(B, 0xFF, 0, 1000, "m"))) << "the oldest was forgotten";
  EXPECT_FALSE(t.in.onMessageFrame(contactMsg(B, 0xFF, 0, 1300, "m")));
}

TEST(WebIncoming, DuplicatesAreFoundInTheHistory) {
  Rig t;
  t.up();
  std::string history =
    "{\"s\":1,\"c\":\"c:" + hexOfKey(B) + "\",\"m\":{\"id\":\"a1\",\"d\":\"i\",\"t\":\"before\",\"ts\":50,\"snr\":null}}\n"
    "{\"c\":\"c:" + hexOfKey(B) + "\",\"m\":{\"id\":\"a2\",\"d\":\"o\",\"t\":\"mine\",\"ts\":51}}\n"                      // outgoing: not an incoming message
    "{\"c\":\"ch:a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1\",\"m\":{\"id\":\"a3\",\"d\":\"i\",\"from\":\"Al\",\"t\":\"hello\",\"ts\":52}}\n"
    "{\"c\":\"c:" + hexOfKey(R1) + "\",\"m\":{\"id\":\"a4\",\"d\":\"i\",\"t\":\"gone\",\"ts\":53}}\n"
    "{\"c\":\"c:" + hexOfKey(R1) + "\",\"del\":1}\n"
    "this is not json {\"d\":\"i\"\n";
  t.in.loadHistory(history);
  EXPECT_FALSE(t.in.onMessageFrame(contactMsg(B, 0xFF, 0, 50, "before")));
  EXPECT_TRUE(t.in.onMessageFrame(contactMsg(B, 0xFF, 0, 51, "mine"))) << "an outgoing message is not a received one";
  EXPECT_FALSE(t.in.onMessageFrame(chanMsg(0, 1, 52, "Al: hello")));
  EXPECT_TRUE(t.in.onMessageFrame(contactMsg(R1, 0xFF, 0, 53, "gone"))) << "the conversation was forgotten";
}

TEST(WebIncoming, ForgettingAConversationForgetsItsMessages) {
  Rig t;
  t.up();
  t.in.onMessageFrame(contactMsg(B, 0xFF, 0, 5, "x"));
  t.in.forgetConversation("c:" + hexOfKey(B));
  EXPECT_TRUE(t.in.onMessageFrame(contactMsg(B, 0xFF, 0, 5, "x")));
}

// ---------------------------------------------------------------- sync

TEST(WebIncoming, SyncStartsOnlyWhenTheCacheIsReadyAndStarted) {
  Rig t;
  t.in.tick();
  EXPECT_TRUE(t.p.q.empty());
  t.in.start();
  t.in.tick();
  EXPECT_TRUE(t.p.q.empty()) << "the node's contacts are not known yet";
  Rig u;
  u.bringUp();
  u.in.tick();
  EXPECT_TRUE(u.p.q.empty()) << "not started (the old inbox comes first)";
  u.in.start();
  u.in.tick();
  ASSERT_EQ(1u, u.p.q.size());
  EXPECT_EQ(std::string("\x0a", 1), u.front());
  u.in.tick();
  EXPECT_EQ(1u, u.p.q.size()) << "one at a time";
}

TEST(WebIncoming, SyncKeepsAskingWhileMessagesComeAndThenWaits) {
  Rig t;
  t.up();
  std::string f1 = contactMsg(B, 0xFF, 0, 5, "one"), f2 = contactMsg(B, 0xFF, 0, 6, "two");
  t.in.tick();
  t.answer(std::string("\x0a", 1));   // nothing yet: the next safety poll is 30 s away
  t.in.tick();
  EXPECT_TRUE(t.p.q.empty());
  t.in.wake();                          // a message arrives
  t.in.tick();
  t.p.path_recs[f1] = pathRec(1, "\x44");
  t.answer(f1);
  ASSERT_EQ(1u, t.p.lines.size());
  t.in.tick();
  ASSERT_EQ(1u, t.p.q.size()) << "asks again at once: there may be more";
  t.answer(f2);
  t.in.tick();
  t.answer(std::string("\x0a", 1));   // NO_MORE_MESSAGES
  EXPECT_EQ(2u, t.p.lines.size());
  t.in.tick();
  EXPECT_TRUE(t.p.q.empty());
  t.p.advance(29000);
  t.in.tick();
  EXPECT_TRUE(t.p.q.empty());
  t.p.advance(1500);
  t.in.tick();
  EXPECT_EQ(1u, t.p.q.size()) << "the safety poll";
}

TEST(WebIncoming, MessageWaitingWakesTheSyncAtOnce) {
  Rig t;
  t.up();
  t.in.tick();
  t.answer(std::string("\x0a", 1));
  t.in.tick();
  EXPECT_TRUE(t.p.q.empty());
  t.in.wake();
  t.in.tick();
  EXPECT_EQ(1u, t.p.q.size());
}

TEST(WebIncoming, WakeWhileAskingMeansAskingAgain) {
  Rig t;
  t.up();
  t.in.tick();
  t.in.wake();
  t.answer(std::string("\x0a", 1));
  t.in.tick();
  EXPECT_EQ(1u, t.p.q.size());
}

TEST(WebIncoming, ErrorOrNoAnswerToSyncWaitsToo) {
  Rig t;
  t.up();
  t.in.tick();
  t.answer(errReply());
  t.in.tick();
  EXPECT_TRUE(t.p.q.empty());
  t.p.advance(30001);
  t.in.tick();
  t.answer("");
  t.in.tick();
  EXPECT_TRUE(t.p.q.empty());
}

TEST(WebIncoming, SyncQueueFullTriesAgainSoon) {
  Rig t;
  t.up();
  t.p.accept = false;
  t.in.tick();
  t.p.accept = true;
  t.in.tick();
  EXPECT_TRUE(t.p.q.empty());
  t.p.advance(2001);
  t.in.tick();
  EXPECT_EQ(1u, t.p.q.size());
}

// ---------------------------------------------------------------- the old inbox

TEST(WebIncoming, InboxOfTheEarlierBuildIsFiled) {
  Rig t;
  t.bringUp();
  std::string f1 = contactMsg(B, 2, 0, 100, "from the spool");
  std::string f2 = chanMsg(0, 0xFF, 101, "Al: channel from the spool");
  std::string f3 = contactMsg(B, 2, 0, 100, "from the spool");   // a copy
  std::string rec = pathRec(2, "\x11\x22");
  std::string data;
  auto add = [&](const std::string& r) { data.push_back((char)(r.size() & 0xFF)); data.push_back((char)(r.size() >> 8)); data += r; };
  std::string f4 = contactMsg(B, 2, 0, 104, "no record of its own");   // the record before f1 was for f1 only
  add(rec); add(f1); add(f2); add(f3); add(f4);
  EXPECT_EQ(3u, t.in.importInbox(data));
  ASSERT_GE(t.p.lines.size(), 2u);
  Line a(t.p.lines[0]);
  EXPECT_EQ("from the spool", a.m()["t"].as<std::string>());
  EXPECT_EQ("1122", a.m()["path"].as<std::string>());
  Line b(t.p.lines[1]);
  EXPECT_EQ("ch:a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1", b.c());
  EXPECT_FALSE(b.m()["path"].is<const char*>());
  ASSERT_GE(t.p.lines.size(), 3u);
  Line d(t.p.lines[2]);
  EXPECT_EQ("no record of its own", d.m()["t"].as<std::string>());
  EXPECT_FALSE(d.m()["path"].is<const char*>()) << "a path record belongs to the one message after it";
}

TEST(WebIncoming, InboxWithATornEndFilesWhatIsWhole) {
  Rig t;
  t.bringUp();
  std::string f1 = contactMsg(B, 0xFF, 0, 100, "whole");
  std::string data;
  data.push_back((char)f1.size()); data.push_back(0); data += f1;
  data.push_back((char)200); data.push_back(0); data += "cut short";
  EXPECT_EQ(1u, t.in.importInbox(data));
  EXPECT_EQ(0u, t.in.importInbox(""));
  EXPECT_EQ(0u, t.in.importInbox(std::string("\x00\x00", 2)));
}

// ---------------------------------------------------------------- learning a route

namespace {
// run the two commands of a route learning; returns the ADD_UPDATE_CONTACT frame or "" if it did not get that far
std::string learn(Rig& t, const std::string& contact_reply, bool add_ok = true) {
  if (t.p.q.empty()) return "";
  t.answer(contact_reply);
  if (t.p.q.empty()) return "";
  std::string add = t.front();
  t.answer(add_ok ? okReply() : errReply(3));
  return add;
}
}  // namespace

TEST(WebIncomingRoute, ReversedPathIsStoredAndACardWritten) {
  Rig t;
  t.up();
  std::string f = contactMsg(B, 2, 0, 100, "through two");
  t.p.path_recs[f] = pathRec(2, "\x11\x22");
  t.in.onMessageFrame(f);
  ASSERT_EQ(1u, t.p.q.size());
  EXPECT_EQ(std::string("\x1e", 1) + keyOf(B), t.front());
  std::string add = learn(t, contactFrame(3, B, 1, "Bee"));
  ASSERT_EQ(144u, add.size());
  EXPECT_EQ(9, (uint8_t)add[0]);
  EXPECT_EQ(keyOf(B), add.substr(1, 32));
  EXPECT_EQ(2, (uint8_t)add[35]) << "two hops, one-byte tags";
  EXPECT_EQ(std::string("\x22\x11", 2), add.substr(36, 2)) << "reversed";
  EXPECT_EQ(std::string(62, '\0'), add.substr(38, 62));
  EXPECT_EQ("Bee", add.substr(100, 3));
  ASSERT_EQ(2u, t.p.lines.size());
  EXPECT_EQ((std::vector<std::string>{ "b1b1" }), t.p.paths_changed) << "the page is told to look at its contacts again";
  Line card(t.p.lines[1]);
  EXPECT_EQ("c:" + hexOfKey(B), card.c());
  EXPECT_EQ("s", card.m()["d"].as<std::string>());
  EXPECT_EQ("Route learned from this message", card.m()["title"].as<std::string>());
  EXPECT_EQ("", card.m()["rows"][0][0].as<std::string>());
  EXPECT_EQ("Messages to Bee now go through Rep2 (22) \xE2\x86\x92 Rep1 (11), the way this one came in reverse.", card.m()["rows"][0][1].as<std::string>());
  EXPECT_EQ(1764150000u, card.m()["ts"].as<uint32_t>());
}

TEST(WebIncomingRoute, TagsOfTwoBytes) {
  Rig t;
  t.up();
  std::string f = contactMsg(B, 0x40 | 2, 0, 100, "wide");
  t.p.path_recs[f] = pathRec(0x42, std::string("\x11\x12\x21\x22", 4));
  t.in.onMessageFrame(f);
  std::string add = learn(t, contactFrame(3, B, 1, "Bee"));
  ASSERT_EQ(144u, add.size());
  EXPECT_EQ((1 << 6) | 2, (uint8_t)add[35]);
  EXPECT_EQ(std::string("\x21\x22\x11\x12", 4), add.substr(36, 4));
  // named by the first bytes of the tag: none of the contacts has these, so the tag stands for itself
  Line card(t.p.lines[1]);
  EXPECT_NE(std::string::npos, card.m()["rows"][0][1].as<std::string>().find("2122 \xE2\x86\x92 1112"));
}

TEST(WebIncomingRoute, HeardFirstHandStoresADirectRoute) {
  Rig t;
  t.up();
  t.in.onMessageFrame(contactMsg(B, 0, 0, 100, "right here"));
  std::string add = learn(t, contactFrame(3, B, 1, "Bee"));
  ASSERT_EQ(144u, add.size());
  EXPECT_EQ(0, (uint8_t)add[35]);
  Line card(t.p.lines[1]);
  EXPECT_EQ("It was heard first-hand, so messages to Bee are now sent straight to it.", card.m()["rows"][0][1].as<std::string>());
}

TEST(WebIncomingRoute, ContactWithoutANameIsNamedByItsKey) {
  Rig t;
  t.up();
  t.in.onMessageFrame(contactMsg(0x33, 0, 0, 100, "from the room server"));
  learn(t, contactFrame(3, 0x33, 3, ""));
  EXPECT_NE(std::string::npos, Line(t.p.lines[1]).m()["rows"][0][1].as<std::string>().find("messages to 33333333 are now"));
}

TEST(WebIncomingRoute, HopsAreNamedLikeThePageDoes) {
  Rig t;
  t.up();
  // 0x44 is no repeater we know: the tag stands for itself
  std::string f = contactMsg(B, 1, 0, 100, "x");
  t.p.path_recs[f] = pathRec(1, "\x44");
  t.in.onMessageFrame(f);
  learn(t, contactFrame(3, B, 1, "Bee"));
  EXPECT_NE(std::string::npos, Line(t.p.lines[1]).m()["rows"][0][1].as<std::string>().find("go through 44, the way"));
  // two repeaters whose keys start with the same byte: not named
  std::string r1 = contactFrame(0x8A, 0x51, 2, "Five A"), r2 = contactFrame(0x8A, 0x51, 2, "Five B");
  r2[32] = (char)0x99;
  t.cache.onPush((const uint8_t*)r1.data(), r1.size());
  t.cache.onPush((const uint8_t*)r2.data(), r2.size());
  std::string g = contactMsg(R1, 1, 0, 101, "y");
  t.p.path_recs[g] = pathRec(1, "\x51");
  t.in.onMessageFrame(g);
  learn(t, contactFrame(3, R1, 2, "Rep1"));
  EXPECT_NE(std::string::npos, Line(t.p.lines.back()).m()["rows"][0][1].as<std::string>().find("go through 51 (one of 2 known), the way"));
  // a chat contact with the tag as its prefix is no repeater
  std::string h = contactMsg(R2, 1, 0, 102, "z");
  t.p.path_recs[h] = pathRec(1, "\xB1");
  t.in.onMessageFrame(h);
  learn(t, contactFrame(3, R2, 2, "Rep2"));
  EXPECT_NE(std::string::npos, Line(t.p.lines.back()).m()["rows"][0][1].as<std::string>().find("go through b1, the way"));
}

TEST(WebIncomingRoute, NothingLearnedWhereItMustNot) {
  Rig t;
  t.up();
  // a route is stored already
  std::string f = contactMsg(B, 1, 0, 1, "has a route");
  t.p.path_recs[f] = pathRec(1, "\x44");
  t.in.onMessageFrame(f);
  ASSERT_EQ(1u, t.p.q.size());
  std::string add = learn(t, contactFrame(3, B, 1, "Bee", 1, "\x77"));
  EXPECT_EQ("", add);
  EXPECT_EQ(1u, t.p.lines.size()) << "no card";
  EXPECT_TRUE(t.p.paths_changed.empty());

  // a command reply, not a chat message
  std::string cli = contactMsg(R1, 1, 1, 2, "reply");
  t.p.path_recs[cli] = pathRec(1, "\x55");
  t.in.onMessageFrame(cli);
  EXPECT_TRUE(t.p.q.empty());
  // a room post
  std::string post = contactMsg(ROOM, 1, 2, 3, "post", true, 4, std::string(4, '\x33'));
  t.p.path_recs[post] = pathRec(1, "\x55");
  t.in.onMessageFrame(post);
  EXPECT_TRUE(t.p.q.empty());
  // along a direct route: nothing to reverse
  t.in.onMessageFrame(contactMsg(B, 0xFF, 0, 4, "direct"));
  EXPECT_TRUE(t.p.q.empty());
  // a sender the node does not know
  t.in.onMessageFrame(contactMsg(0x77, 1, 0, 5, "stranger"));
  EXPECT_TRUE(t.p.q.empty());
  // a channel message
  t.in.onMessageFrame(chanMsg(0, 2, 6, "Al: hello"));
  EXPECT_TRUE(t.p.q.empty());
  // hops but no repeaters noted for it
  t.in.onMessageFrame(contactMsg(B, 2, 0, 7, "path lost"));
  EXPECT_TRUE(t.p.q.empty());
  // a copy of a message already filed
  t.in.onMessageFrame(contactMsg(B, 0, 0, 8, "once"));
  learn(t, contactFrame(3, B, 1, "Bee"));
  size_t lines = t.p.lines.size();
  t.in.onMessageFrame(contactMsg(B, 0, 0, 8, "once"));
  EXPECT_TRUE(t.p.q.empty());
  EXPECT_EQ(lines, t.p.lines.size());
}

TEST(WebIncomingRoute, TheNodeRefusingTheRouteWritesNoCard) {
  Rig t;
  t.up();
  t.in.onMessageFrame(contactMsg(B, 0, 0, 100, "x"));
  std::string add = learn(t, contactFrame(3, B, 1, "Bee"), false);
  EXPECT_EQ(144u, add.size());
  EXPECT_EQ(1u, t.p.lines.size());
  EXPECT_TRUE(t.p.paths_changed.empty());
}

TEST(WebIncomingRoute, NoAnswerToTheLookupGivesUp) {
  Rig t;
  t.up();
  t.in.onMessageFrame(contactMsg(B, 0, 0, 100, "x"));
  t.answer("");
  EXPECT_TRUE(t.p.q.empty());
  // and a later message can try again
  t.in.onMessageFrame(contactMsg(B, 0, 0, 101, "y"));
  EXPECT_EQ(1u, t.p.q.size());
}

TEST(WebIncomingRoute, OneLearningAtATimePerContact) {
  Rig t;
  t.up();
  t.in.onMessageFrame(contactMsg(B, 0, 0, 100, "x"));
  t.in.onMessageFrame(contactMsg(B, 0, 0, 101, "y"));
  EXPECT_EQ(1u, t.p.q.size());
  learn(t, contactFrame(3, B, 1, "Bee"));
  t.in.onMessageFrame(contactMsg(B, 0, 0, 102, "z"));
  EXPECT_EQ(1u, t.p.q.size()) << "free again";
}

TEST(WebIncomingRoute, TooLongARouteIsNotStored) {
  Rig t;
  t.up();
  std::string f = contactMsg(B, 0x40 | 33, 0, 100, "long");   // 33 hops of 2 bytes: 66 bytes
  t.p.path_recs[f] = pathRec(0x40 | 33, std::string(66, 'x'));
  t.in.onMessageFrame(f);
  EXPECT_TRUE(t.p.q.empty());
}

// ================================================================ channel datagrams (MCOimg pictures)
//
// docs/pi-meshcore/mcoimg-viewing.md, "Service". A GROUP_DATA datagram reaches the client as
//   27 (RESP_CODE_CHANNEL_DATA_RECV), snr x4, 0, 0, channel idx, path_len, data_type (u16 LE), data_len, data
// One whose data_type is 0x0120 (MCO Advanced) is filed in its channel as an incoming line with "t":"", "dt":288 and
// "data" (the application data, lower-case hex); "from" is the sender name of the envelope, or "Unknown". The service
// does not decode pictures. A datagram has no timestamp: "ts" is the time it was filed, and the same data in the same
// channel within 300 s of one already filed is a copy.

namespace {
std::string chanData(uint8_t idx, uint8_t path_len, uint16_t data_type, const std::string& data, int snr4 = -12, int declared_len = -1) {
  std::string f;
  f.push_back(27); f.push_back((char)snr4); f.push_back(0); f.push_back(0);
  f.push_back((char)idx);
  f.push_back((char)path_len);
  f.push_back((char)(data_type & 0xFF)); f.push_back((char)(data_type >> 8));
  f.push_back((char)(declared_len < 0 ? (int)data.size() : declared_len));
  return f + data;
}
std::string varuint(size_t n) { std::string s; do { uint8_t b = n & 0x7F; n >>= 7; if (n) b |= 0x80; s.push_back((char)b); } while (n); return s; }
// the MCO Advanced envelope: name length (varuint), name, subtype/revision byte, body
std::string envelope(const std::string& name, uint8_t sv, const std::string& body) { return varuint(name.size()) + name + std::string(1, (char)sv) + body; }
// a real MCOimg v3 body (the upstream fixture "rawGlobal": 4x2 master4)
const std::string V3_BODY("\x7a\x01\x8d\x00\x42\xbe\x01", 7);
const uint32_t NOW_S = 1764150000u;   // FakePort's wall clock at the start, in seconds
}  // namespace

TEST(WebIncomingDatagram, APictureIsFiledInItsChannelAsADataLine) {
  Rig t;
  t.up();
  std::string data = envelope("Ann", 0x13, V3_BODY);
  std::string f = chanData(0, 2, 0x0120, data);
  t.p.path_recs[f] = pathRec(2, "\x11\x22");
  EXPECT_TRUE(t.in.onMessageFrame(f));
  ASSERT_EQ(1u, t.p.lines.size());
  Line l = t.last();
  EXPECT_EQ("ch:a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1", l.c());
  EXPECT_EQ("000000000001", l.m()["id"].as<std::string>());
  EXPECT_EQ("i", l.m()["d"].as<std::string>());
  EXPECT_TRUE(l.m()["t"].is<const char*>()) << "\"t\" is there, and empty";
  EXPECT_EQ("", l.m()["t"].as<std::string>());
  EXPECT_EQ(NOW_S, l.m()["ts"].as<uint32_t>()) << "a datagram carries no time: the time it was filed";
  EXPECT_FLOAT_EQ(-3.0f, l.m()["snr"].as<float>());
  EXPECT_EQ(2, l.m()["hops"].as<int>());
  EXPECT_EQ("1122", l.m()["path"].as<std::string>());
  EXPECT_EQ(1, l.m()["ps"].as<int>());
  EXPECT_EQ("Ann", l.m()["from"].as<std::string>());
  EXPECT_EQ(288, l.m()["dt"].as<int>());
  EXPECT_EQ(hex(data), l.m()["data"].as<std::string>()) << "the whole application data, lower-case hex";
  EXPECT_EQ("03416e6e137a018d0042be01", l.m()["data"].as<std::string>());
  EXPECT_FALSE(l.m()["cli"].is<int>());
  EXPECT_FALSE(l.m()["rx"].is<const char*>());
  EXPECT_TRUE(t.p.path_recs.empty()) << "its path record was taken";
  EXPECT_TRUE(t.p.q.empty()) << "no route learning from a channel datagram";
}

TEST(WebIncomingDatagram, HopsLikeAChannelText) {
  Rig t;
  t.up();
  EXPECT_TRUE(t.in.onMessageFrame(chanData(2, 0xFF, 0x0120, envelope("Bo", 0x14, "\x01\x02"), 26)));
  Line l = t.last();
  EXPECT_EQ("ch:a2a2a2a2a2a2a2a2a2a2a2a2a2a2a2a2", l.c());
  EXPECT_TRUE(l.m()["hops"].isNull()) << "0xFF: not a flood";
  EXPECT_FALSE(l.m()["path"].is<const char*>());
  EXPECT_FLOAT_EQ(6.5f, l.m()["snr"].as<float>());
  EXPECT_TRUE(t.in.onMessageFrame(chanData(0, 0, 0x0120, envelope("Bo", 0x14, "\x01\x03"))));
  EXPECT_EQ(0, t.last().m()["hops"].as<int>()) << "heard first-hand";
  std::string w = chanData(0, 0x40 | 2, 0x0120, envelope("Bo", 0x14, "\x01\x04"));
  t.p.path_recs[w] = pathRec(0x42, std::string("\x11\x12\x21\x22", 4));
  EXPECT_TRUE(t.in.onMessageFrame(w));
  EXPECT_EQ("11122122", t.last().m()["path"].as<std::string>());
  EXPECT_EQ(2, t.last().m()["ps"].as<int>());
  EXPECT_EQ(2, t.last().m()["hops"].as<int>());
}

TEST(WebIncomingDatagram, SenderNameFromTheEnvelope) {
  Rig t;
  t.up();
  t.in.onMessageFrame(chanData(0, 1, 0x0120, envelope("Zo\xC3\xAB \xF0\x9F\x99\x82", 0x13, V3_BODY)));
  EXPECT_EQ("Zo\xC3\xAB \xF0\x9F\x99\x82", t.last().m()["from"].as<std::string>()) << "UTF-8 as it is";
  std::string longName(130, 'n');
  t.in.onMessageFrame(chanData(0, 1, 0x0120, envelope(longName, 0x13, V3_BODY)));
  EXPECT_EQ(longName, t.last().m()["from"].as<std::string>()) << "a two-byte name length";
  t.in.onMessageFrame(chanData(0, 1, 0x0120, envelope("", 0x13, V3_BODY)));
  EXPECT_EQ("Unknown", t.last().m()["from"].as<std::string>()) << "an empty name";
  EXPECT_EQ(3u, t.p.lines.size());
}

TEST(WebIncomingDatagram, WhatIsNotAnEnvelopeIsFiledFromUnknown) {
  Rig t;
  t.up();
  const std::string bad[] = {
    std::string("\x80", 1),                                   // a name length cut short
    std::string("\x80\x80\x80\x80\x80\x01\x13", 7),           // a name length of six bytes
    std::string("\x83\x00" "ABC\x13\x00", 7),                 // a name length with a leading zero group
    std::string("\x05" "AB\x13", 4),                          // a name longer than the data
    std::string("\x03" "ABC", 4),                             // no subtype byte after the name
    std::string("\x02\xC3\x28\x13\x7a\x01", 6),               // a name that is not UTF-8
    std::string(),                                            // nothing at all
  };
  uint8_t n = 0;
  for (const std::string& data : bad) {
    SCOPED_TRACE(hex(data));
    EXPECT_TRUE(t.in.onMessageFrame(chanData(0, 1, 0x0120, data, -12 + n++)));
    EXPECT_EQ("Unknown", t.last().m()["from"].as<std::string>());
    EXPECT_EQ(hex(data), t.last().m()["data"].as<std::string>()) << "kept as it came";
    EXPECT_EQ(288, t.last().m()["dt"].as<int>());
  }
  EXPECT_EQ(7u, t.p.lines.size());
}

TEST(WebIncomingDatagram, EverySubtypeUnder0x0120IsFiledThePageDecides) {
  Rig t;
  t.up();
  const uint8_t svs[] = { 0x13, 0x14, 0x15, 0x20, 0x31, 0x55, 0x10 };
  for (uint8_t sv : svs) EXPECT_TRUE(t.in.onMessageFrame(chanData(0, 1, 0x0120, envelope("Al", sv, "\x09\x09"))));
  EXPECT_EQ(7u, t.p.lines.size());
  EXPECT_EQ("Al", t.last().m()["from"].as<std::string>());
}

TEST(WebIncomingDatagram, OtherDataTypesAreIgnored) {
  Rig t;
  t.up();
  std::string data = envelope("Ann", 0x13, V3_BODY);
  const uint16_t types[] = { 0x0000, 0x0100, 0x0110, 0x0121, 0x2001, 0xAE1C, 0xFFF0, 0xFFF1, 0xFFFF };
  for (uint16_t dt : types) EXPECT_FALSE(t.in.onMessageFrame(chanData(0, 1, dt, data))) << dt;
  EXPECT_TRUE(t.p.lines.empty());
  EXPECT_TRUE(t.in.onMessageFrame(chanData(0, 1, 0x0120, data))) << "the same data under 0x0120 is filed: nothing was remembered from the others";
}

TEST(WebIncomingDatagram, MalformedFramesAndUnknownChannelsAreDropped) {
  Rig t;
  t.up();
  std::string data = envelope("Ann", 0x13, V3_BODY);
  std::string f = chanData(0, 1, 0x0120, data);
  for (size_t n = 0; n < 9; n++) EXPECT_FALSE(t.in.onMessageFrame(f.substr(0, n))) << "cut to " << n;
  EXPECT_FALSE(t.in.onMessageFrame(chanData(0, 1, 0x0120, data, -12, (int)data.size() + 1))) << "data_len beyond the frame";
  EXPECT_FALSE(t.in.onMessageFrame(chanData(1, 1, 0x0120, data))) << "an empty slot";
  EXPECT_FALSE(t.in.onMessageFrame(chanData(9, 1, 0x0120, data))) << "beyond the list";
  EXPECT_TRUE(t.p.lines.empty());
  // bytes after data_len are not part of the data
  EXPECT_TRUE(t.in.onMessageFrame(chanData(0, 1, 0x0120, data, -12, (int)data.size()) + "zz"));
  EXPECT_EQ(hex(data), t.last().m()["data"].as<std::string>());
}

TEST(WebIncomingDatagram, TheSameDataInTheSameChannelWithin300sIsACopy) {
  Rig t;
  t.up();
  std::string data = envelope("Ann", 0x13, V3_BODY);
  EXPECT_TRUE(t.in.onMessageFrame(chanData(0, 1, 0x0120, data)));
  EXPECT_FALSE(t.in.onMessageFrame(chanData(0, 3, 0x0120, data, 20))) << "another way, another SNR: still a copy";
  t.p.advance(300000);
  EXPECT_FALSE(t.in.onMessageFrame(chanData(0, 1, 0x0120, data))) << "300 s after: a copy";
  EXPECT_EQ(1u, t.p.lines.size());
  t.p.advance(1000);
  EXPECT_TRUE(t.in.onMessageFrame(chanData(0, 1, 0x0120, data))) << "301 s after the one filed: a new picture";
  EXPECT_EQ(NOW_S + 301, t.last().m()["ts"].as<uint32_t>());
  t.p.advance(200000);
  EXPECT_FALSE(t.in.onMessageFrame(chanData(0, 1, 0x0120, data))) << "200 s after the second one";
  EXPECT_EQ(2u, t.p.lines.size());
}

TEST(WebIncomingDatagram, OtherDataOrAnotherChannelIsNoCopy) {
  Rig t;
  t.up();
  std::string data = envelope("Ann", 0x13, V3_BODY);
  std::string renonced = data;
  renonced[5] = (char)0x7b;   // another packet nonce: the same picture sent again
  EXPECT_TRUE(t.in.onMessageFrame(chanData(0, 1, 0x0120, data)));
  EXPECT_TRUE(t.in.onMessageFrame(chanData(0, 1, 0x0120, renonced)));
  EXPECT_TRUE(t.in.onMessageFrame(chanData(2, 1, 0x0120, data))) << "another channel";
  EXPECT_TRUE(t.in.onMessageFrame(chanData(0, 1, 0x0120, envelope("Bob", 0x13, V3_BODY)))) << "another sender name";
  EXPECT_EQ(4u, t.p.lines.size());
  // a channel text does not take part
  EXPECT_TRUE(t.in.onMessageFrame(chanMsg(0, 1, NOW_S, "Ann: hi")));
  EXPECT_FALSE(t.in.onMessageFrame(chanData(0, 1, 0x0120, data)));
}

TEST(WebIncomingDatagram, CopiesAreFoundInTheHistory) {
  Rig t;
  t.up();
  std::string data = envelope("Ann", 0x13, V3_BODY), old = envelope("Ann", 0x13, std::string("\x55\x01\x8d\x00\x42\xbe\x01", 7));
  std::string history =
    "{\"s\":7,\"c\":\"ch:a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1\",\"m\":{\"id\":\"d1\",\"d\":\"i\",\"t\":\"\",\"ts\":" + std::to_string(NOW_S - 100) +
    ",\"snr\":-3,\"hops\":1,\"from\":\"Ann\",\"dt\":288,\"data\":\"" + hex(data) + "\"}}\n"
    "{\"s\":8,\"c\":\"ch:a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1\",\"m\":{\"id\":\"d2\",\"d\":\"i\",\"t\":\"\",\"ts\":" + std::to_string(NOW_S - 400) +
    ",\"snr\":-3,\"hops\":1,\"from\":\"Ann\",\"dt\":288,\"data\":\"" + hex(old) + "\"}}\n";
  t.in.loadHistory(history);
  EXPECT_FALSE(t.in.onMessageFrame(chanData(0, 1, 0x0120, data))) << "filed 100 s ago, before a restart";
  EXPECT_TRUE(t.in.onMessageFrame(chanData(0, 1, 0x0120, old))) << "filed 400 s ago";
  EXPECT_TRUE(t.in.onMessageFrame(chanData(2, 1, 0x0120, data))) << "in another channel";
}

// A picture this node sent itself (an outgoing "d":"o" line with dt 288 in the history) that comes back from a
// repeater after a restart (the mesh's own duplicate table is gone then) is not filed as received: it counts as one filed
// at the time of that line (docs/pi-meshcore/mcoimg-sending.md, 3.6).
TEST(WebIncomingDatagram, OurOwnSentPictureInTheHistoryIsNotFiledWhenHeardBack) {
  Rig t;
  t.up();
  std::string data = envelope("Pi", 0x13, V3_BODY), older = envelope("Pi", 0x13, std::string("\x55\x01\x8d\x00\x42\xbe\x01", 7));
  std::string out = ",\"ob\":1,\"attempt\":0,\"st\":\"chsent\",\"sends\":1,\"rep\":null,\"quiet\":null,\"err\":null,\"dt\":288,\"data\":\"";
  std::string history =
    "{\"s\":7,\"c\":\"ch:a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1\",\"m\":{\"id\":\"o1\",\"d\":\"o\",\"t\":\"\",\"ts\":" + std::to_string(NOW_S - 100) + out + hex(data) + "\"}}\n"
    "{\"s\":8,\"c\":\"ch:a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1\",\"m\":{\"id\":\"o2\",\"d\":\"o\",\"t\":\"\",\"ts\":" + std::to_string(NOW_S - 400) + out + hex(older) + "\"}}\n"
    "{\"s\":9,\"c\":\"ch:a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1\",\"m\":{\"id\":\"o3\",\"d\":\"o\",\"t\":\"Pi: hi\",\"ts\":" + std::to_string(NOW_S - 10) +
    ",\"ob\":1,\"attempt\":0,\"st\":\"chsent\",\"sends\":1}}\n";
  t.in.loadHistory(history);
  EXPECT_FALSE(t.in.onMessageFrame(chanData(0, 1, 0x0120, data))) << "our own picture, sent 100 s ago, heard back";
  EXPECT_TRUE(t.p.lines.empty());
  EXPECT_TRUE(t.in.onMessageFrame(chanData(0, 1, 0x0120, older))) << "sent 400 s ago: a new picture";
  EXPECT_TRUE(t.in.onMessageFrame(chanData(2, 1, 0x0120, data))) << "the same bytes in another channel";
  EXPECT_TRUE(t.in.onMessageFrame(chanMsg(0, 1, NOW_S, "Pi: hi"))) << "an outgoing text in the history changes nothing for texts";
}

TEST(WebIncomingDatagram, AntennaFieldsLikeAChannelText) {
  Rig t;
  t.up();
  std::string f = chanData(0, 2, 0x0120, envelope("Ann", 0x13, V3_BODY), 39);   // the frame carries the better SNR (the Yagi's)
  t.p.path_recs[f] = pathRec(2, "\x11\x22") + rxRec(2, -12, 39, -75);
  t.in.onMessageFrame(f);
  Line l = t.last();
  EXPECT_EQ("b", l.m()["rx"].as<std::string>());
  EXPECT_FLOAT_EQ(-3.0f, l.m()["snr"].as<float>()) << "the vertical antenna's";
  EXPECT_FLOAT_EQ(9.75f, l.m()["ysnr"].as<float>());
  EXPECT_EQ(-75, l.m()["yrssi"].as<int>());
  EXPECT_EQ("1122", l.m()["path"].as<std::string>());
  std::string g = chanData(0, 0xFF, 0x0120, envelope("Ann", 0x14, "\x01\x02"), 26);
  t.p.path_recs[g] = rxRec(1, 26, 26, -97);
  t.in.onMessageFrame(g);
  EXPECT_EQ("y", t.last().m()["rx"].as<std::string>());
  EXPECT_FLOAT_EQ(6.5f, t.last().m()["ysnr"].as<float>());
  EXPECT_EQ(-97, t.last().m()["yrssi"].as<int>());
  EXPECT_TRUE(t.last().m()["hops"].isNull());
}

TEST(WebIncomingDatagram, TheSyncFilesADatagramAndAsksAgainAtOnce) {
  Rig t;
  t.up();
  t.in.tick();
  ASSERT_EQ(std::string("\x0a", 1), t.front());
  std::string f = chanData(0, 1, 0x0120, envelope("Ann", 0x13, V3_BODY));
  t.p.path_recs[f] = pathRec(1, "\x44");
  t.answer(f);
  ASSERT_EQ(1u, t.p.lines.size());
  EXPECT_EQ("44", t.last().m()["path"].as<std::string>());
  t.in.tick();
  ASSERT_EQ(1u, t.p.q.size()) << "a datagram is a message: there may be more";
  t.answer(chanData(0, 1, 0x0100, "x"));   // one this service does not file is still a message: ask again
  t.in.tick();
  EXPECT_EQ(1u, t.p.q.size());
  t.answer(std::string("\x0a", 1));
  t.in.tick();
  EXPECT_TRUE(t.p.q.empty());
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
