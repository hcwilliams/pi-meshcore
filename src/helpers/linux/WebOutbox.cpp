#include "WebOutbox.h"

#if defined(ARDULINUX_PLATFORM) || defined(LINUX_PLATFORM) || defined(MESHCORE_HOST_TEST)

#include <ArduinoJson.h>
#include <algorithm>
#include <string.h>

// companion protocol codes
static const uint8_t CMD_SEND_TXT_MSG = 2;
static const uint8_t CMD_RESET_PATH   = 13;
static const uint8_t RESP_CODE_ERR    = 1;
static const uint8_t RESP_CODE_SENT   = 6;
static const uint8_t ERR_NOT_FOUND    = 2;

static const uint64_t FLOOD_MIN_WAIT_MS = 20000;   // a flood needs time to cross many repeaters and come back
static const unsigned ROUTE_TRIES_NO_FALLBACK = 3; // tries along a route with the fallback turned off
static const unsigned FLOODS_AFTER_PURGE = 2;

// (needed where one of these is passed by reference: a pre-C++17 static member has to be defined too)
const size_t   WebOutbox::MAX_ACTIVE;
const size_t   WebOutbox::MAX_LIVE;
const size_t   WebOutbox::MAX_TEXT;
const unsigned WebOutbox::MAX_TRIES;
const size_t   WebOutbox::KEEP_CODES;
const size_t   WebOutbox::NODE_ACK_SLOTS;
const uint64_t WebOutbox::LATE_WINDOW_MS;
const uint64_t WebOutbox::SAVE_EVERY_MS;
const uint64_t WebOutbox::MAX_WAIT_MS;

WebOutbox::OutMsg::OutMsg()
    : ts(0), attempt(0), st(QUEUED), flood(-1), on_route(0), floods(0), purged(false), late(false), cancelled(false),
      ack(0), trip(0), allowed(0), due_ms(0), wait_ms(0), final_ms(0), order(0), slot(false), serial(0) {
  memset(key, 0, sizeof(key));
}

// ---------------------------------------------------------------- helpers

static bool isHex(const std::string& s, size_t from, size_t n) {
  if (s.size() != from + n) return false;
  for (size_t i = from; i < s.size(); i++) {
    char c = s[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  }
  return true;
}

static std::string hexOf(const uint8_t* p, size_t n) {
  static const char digits[] = "0123456789abcdef";
  std::string out;
  for (size_t i = 0; i < n; i++) { out.push_back(digits[p[i] >> 4]); out.push_back(digits[p[i] & 15]); }
  return out;
}

static void keyFromCid(const std::string& cid, uint8_t key[32]) {
  for (int i = 0; i < 32; i++) {
    char h[3] = { cid[2 + i * 2], cid[3 + i * 2], 0 };
    key[i] = (uint8_t)strtoul(h, NULL, 16);
  }
}

static uint32_t le32(const uint8_t* p) { return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

static uint32_t clamp32(uint64_t v) { return v > 0xFFFFFFFFULL ? 0xFFFFFFFFU : (uint32_t)v; }

// how far 'now' is past 'then', never negative
static uint64_t since(uint64_t now, uint64_t then) { return now > then ? now - then : 0; }
static uint64_t sinceS(int64_t now, int64_t then) { return now > then ? (uint64_t)(now - then) : 0; }

static const char* stName(WebOutbox::St st) {
  switch (st) {
    case WebOutbox::QUEUED: return "queued";
    case WebOutbox::SENDING: return "sending";
    case WebOutbox::SENT: return "sent";
    case WebOutbox::OK: return "ok";
    default: return "fail";
  }
}

static bool validId(const std::string& id) { return isHex(id, 0, 12); }
static bool validCid(const std::string& cid) { return cid.size() == 66 && cid[0] == 'c' && cid[1] == ':' && isHex(cid, 2, 64); }

WebOutbox::WebOutbox(Port& port)
    : _p(port), _next_order(1), _next_serial(1), _busy(false), _dirty(false), _saved_once(false), _last_save(0) {}

WebOutbox::OutMsg* WebOutbox::find(const std::string& id) {
  for (auto& m : _items) if (m.id == id) return &m;
  return NULL;
}
const WebOutbox::OutMsg* WebOutbox::find(const std::string& id) const {
  for (auto& m : _items) if (m.id == id) return &m;
  return NULL;
}

size_t WebOutbox::activeCount() const {
  size_t n = 0;
  for (auto& m : _items) if (m.st == QUEUED || m.st == SENDING || m.st == SENT) n++;
  return n;
}
size_t WebOutbox::liveCount() const {
  size_t n = 0;
  for (auto& m : _items) if (m.slot && m.st != OK && m.st != FAIL) n++;
  return n;
}

// ---------------------------------------------------------------- codes

void WebOutbox::pushRing(uint32_t code) {
  if (!code) return;
  _ring.push_back(code);
  while (_ring.size() > NODE_ACK_SLOTS) _ring.pop_front();
}

// The node remembers the last 8 codes it handed out, and a confirmation is only reported for one
// of those. Sending a ninth would push out the code of a message still waiting: if that one's
// confirmation travels back inside an encrypted path return, it could then never be seen.
bool WebOutbox::ringAllows() const {
  if (_ring.size() < NODE_ACK_SLOTS) return true;
  uint32_t oldest = _ring.front();
  for (auto& m : _items) if (m.st == SENT && m.ack == oldest) return false;
  return true;
}

void WebOutbox::addCode(OutMsg& m, uint32_t code) {
  if (!code) return;
  Ack a;
  a.code = code;
  a.wall_ms = _p.wallMs();
  a.mono_ms = (int64_t)_p.nowMs();
  m.acks.push_back(a);
  _codes[code] = m.id;
}

void WebOutbox::forgetCodes(const OutMsg& m) {
  for (auto& a : m.acks) {
    std::map<uint32_t, std::string>::iterator it = _codes.find(a.code);
    if (it != _codes.end() && it->second == m.id) _codes.erase(it);
  }
  for (size_t i = 0; i < _over_codes.size(); ) {
    if (_over_codes[i].second == m.id) _over_codes.erase(_over_codes.begin() + i); else i++;
  }
}

// Codes of messages that are over stay matchable for a while, but only the newest few: the page
// kept the same bound.
void WebOutbox::trimOverCodes() {
  while (_over_codes.size() > KEEP_CODES) {
    std::pair<uint32_t, std::string> old = _over_codes.front();
    _over_codes.pop_front();
    std::map<uint32_t, std::string>::iterator it = _codes.find(old.first);
    if (it == _codes.end() || it->second != old.second) continue;
    const OutMsg* m = find(old.second);
    if (m == NULL || m->st == OK || m->st == FAIL) _codes.erase(it);
  }
}

void WebOutbox::erase(const std::string& id) {
  for (size_t i = 0; i < _items.size(); i++) {
    if (_items[i].id == id) {
      forgetCodes(_items[i]);
      _items.erase(_items.begin() + i);
      _dirty = true;
      return;
    }
  }
}

// ---------------------------------------------------------------- history lines

// Every line carries all the fields; those that do not apply are null, so a line that replaces an
// earlier one in the page clears what is stale.
std::string WebOutbox::lineText(const OutMsg& m) const {
  JsonDocument d;
  d["c"] = m.cid;
  JsonObject o = d["m"].to<JsonObject>();
  o["id"] = m.id;
  o["d"] = "o";
  o["t"] = m.text;
  o["ts"] = m.ts;
  o["ob"] = 1;
  o["attempt"] = m.attempt;
  o["st"] = (m.st == QUEUED || m.st == SENDING) ? "sending" : stName(m.st);
  if (m.flood < 0) o["flood"] = nullptr; else o["flood"] = m.flood == 1;
  if (m.on_route) o["onRoute"] = m.on_route; else o["onRoute"] = nullptr;
  if (m.floods) o["floods"] = m.floods; else o["floods"] = nullptr;
  if (m.purged) o["purged"] = 1; else o["purged"] = nullptr;
  if (m.ack) o["ack"] = m.ack; else o["ack"] = nullptr;
  if (m.trip) o["trip"] = m.trip; else o["trip"] = nullptr;
  if (m.late) o["late"] = 1; else o["late"] = nullptr;
  if (!m.err.empty()) o["err"] = m.err; else o["err"] = nullptr;
  std::string out;
  serializeJson(d, out);
  return out;
}

void WebOutbox::line(const OutMsg& m) {
  _p.history(lineText(m));
  _dirty = true;
}

// ---------------------------------------------------------------- the page's requests

WebOutbox::Status WebOutbox::add(const std::string& id, const std::string& cid, const std::string& text, uint32_t* first_seq) {
  if (!validId(id) || !validCid(cid) || text.empty() || text.size() > MAX_TEXT || text.find('\0') != std::string::npos) return OUT_BAD;
  if (find(id) != NULL) return OUT_DUP;
  if (activeCount() >= MAX_ACTIVE) return OUT_FULL;
  OutMsg m;
  m.id = id;
  m.cid = cid;
  keyFromCid(cid, m.key);
  m.text = text;
  m.ts = clamp32(_p.wallMs() / 1000);
  m.order = _next_order++;
  _items.push_back(m);
  uint32_t s = _p.history(lineText(_items.back()));
  if (first_seq) *first_seq = s;
  _dirty = true;
  return OUT_OK;
}

void WebOutbox::resetForRetry(OutMsg& m, uint32_t ts) {
  m.attempt = 0;
  m.ts = ts;
  m.err.clear();
  m.purged = false;
  m.flood = -1;
  m.on_route = 0;
  m.floods = 0;
  m.late = false;
  m.cancelled = false;
  m.trip = 0;
  m.ack = 0;
  m.st = QUEUED;
  m.slot = false;
  m.due_ms = 0;
  m.order = _next_order++;
  m.serial = _next_serial++;
  // its old codes stay matchable (the late window), and no longer count as belonging to a message that is over
  for (size_t i = 0; i < _over_codes.size(); ) {
    if (_over_codes[i].second == m.id) _over_codes.erase(_over_codes.begin() + i); else i++;
  }
}

WebOutbox::Status WebOutbox::retry(const std::string& id, const std::string& cid, const std::string& text, uint32_t* first_seq) {
  OutMsg* m = find(id);
  if (m == NULL) {
    if (cid.empty() && text.empty()) return OUT_NOT_FOUND;
    if (!validId(id) || !validCid(cid) || text.empty() || text.size() > MAX_TEXT || text.find('\0') != std::string::npos) return OUT_BAD;
    if (activeCount() >= MAX_ACTIVE) return OUT_FULL;
    // a message the page sent itself, or one that left the outbox long ago: adopt it
    OutMsg n;
    n.id = id;
    n.cid = cid;
    keyFromCid(cid, n.key);
    n.text = text;
    n.st = FAIL;
    _items.push_back(n);
    m = &_items.back();
  } else if (m->st != FAIL) {
    return OUT_CONFLICT;
  } else if (activeCount() >= MAX_ACTIVE) {
    return OUT_FULL;
  }
  resetForRetry(*m, clamp32(_p.wallMs() / 1000));
  // to the back of the line: it is a new submission
  for (size_t i = 0; i < _items.size(); i++) {
    if (_items[i].id == id) {
      OutMsg copy = _items[i];
      _items.erase(_items.begin() + i);   // (its codes stay: erase() would forget them)
      _items.push_back(copy);
      break;
    }
  }
  uint32_t s = _p.history(lineText(_items.back()));
  if (first_seq) *first_seq = s;
  _dirty = true;
  return OUT_OK;
}

WebOutbox::Status WebOutbox::cancel(const std::string& id) {
  OutMsg* m = find(id);
  if (m == NULL) return OUT_NOT_FOUND;
  if (m->st == OK || m->st == FAIL) return OUT_CONFLICT;
  m->cancelled = true;
  m->err = "Cancelled";
  m->serial = _next_serial++;   // an answer still on its way is no longer for this try
  finish(*m, FAIL, _p.nowMs());
  line(*m);
  return OUT_OK;
}

void WebOutbox::dropConversation(const std::string& cid) {
  for (size_t i = 0; i < _items.size(); ) {
    if (_items[i].cid == cid) { forgetCodes(_items[i]); _items.erase(_items.begin() + i); _dirty = true; }
    else i++;
  }
}

// ---------------------------------------------------------------- confirmations

void WebOutbox::finish(OutMsg& m, St st, uint64_t now) {
  m.st = st;
  m.slot = false;
  m.final_ms = (int64_t)now;
  for (size_t i = 0; i < _over_codes.size(); ) {
    if (_over_codes[i].second == m.id) _over_codes.erase(_over_codes.begin() + i); else i++;
  }
  for (auto& a : m.acks) _over_codes.push_back(std::make_pair(a.code, m.id));
  trimOverCodes();
  _dirty = true;
}

void WebOutbox::confirm(uint32_t code, uint32_t trip_ms, bool trip_known) {
  std::map<uint32_t, std::string>::iterator it = _codes.find(code);
  if (it == _codes.end()) return;
  OutMsg* m = find(it->second);
  if (m == NULL) { _codes.erase(it); return; }
  if (m->st == OK) return;   // a second copy of the same acknowledgement
  uint64_t now = _p.nowMs();
  if (!trip_known) {
    for (auto& a : m->acks) if (a.code == code) trip_ms = clamp32(sinceS((int64_t)now, a.mono_ms));
  }
  m->late = m->st == FAIL || code != m->ack;
  m->trip = trip_ms;
  m->err.clear();
  m->cancelled = false;
  m->serial = _next_serial++;
  finish(*m, OK, now);
  line(*m);
}

void WebOutbox::onSendConfirmed(uint32_t code, uint32_t trip_ms) { confirm(code, trip_ms, true); }

// packet layout: header, [4 bytes of transport codes], path length, path, payload
void WebOutbox::onRxPacket(const uint8_t* raw, size_t len) {
  if (len < 2 || _codes.empty()) return;
  uint8_t route = raw[0] & 3, type = (raw[0] >> 2) & 15;
  if (type != 3 && type != 10) return;
  size_t i = 1;
  if (route == 0 || route == 3) i += 4;
  if (i >= len) return;
  size_t hops = raw[i] & 63, size = (raw[i] >> 6) + 1;
  i++;
  if (i + hops * size > len) return;
  const uint8_t* payload = raw + i + hops * size;
  size_t n = len - i - hops * size;
  if (type == 3 && n >= 4) confirm(le32(payload), 0, false);
  else if (type == 10 && n >= 5 && (payload[0] & 0x0F) == 3) confirm(le32(payload + 1), 0, false);   // an ACK sent in parts
}

// ---------------------------------------------------------------- tries

// Called every pass of the service loop: waits that ended, tries to start, finished messages to forget.
void WebOutbox::tick() {
  if (_items.empty()) return;
  uint64_t now = _p.nowMs();

  for (size_t i = 0; i < _items.size(); i++) {
    OutMsg& m = _items[i];
    if (m.st == SENT && now >= m.due_ms) timedOut(m, now);
  }

  for (size_t i = 0; i < _items.size(); ) {
    OutMsg& m = _items[i];
    if ((m.st == OK || m.st == FAIL) && sinceS((int64_t)now, m.final_ms) >= LATE_WINDOW_MS) {
      forgetCodes(m);
      _items.erase(_items.begin() + i);
      _dirty = true;
    } else {
      i++;
    }
  }

  // one try at a time: each leaves a code in the node's table, and the check against it
  // (ringAllows) must see the table as the node will have it
  if (_busy) return;
  size_t live = liveCount();
  for (auto& m : _items) {
    if (m.st != QUEUED) continue;
    if (!m.slot && live >= MAX_LIVE) continue;   // waits for a place, in the order submitted
    if (!ringAllows()) return;                   // checked again on the next pass
    startTry(m, now);
    return;
  }
}

void WebOutbox::startTry(OutMsg& m, uint64_t now) {
  (void)now;
  m.slot = true;
  m.st = SENDING;
  m.serial = _next_serial++;
  m.allowed = (uint8_t)_p.routeTries();
  // Tries along the stored route that nobody acknowledged: after as many as the setting allows, the
  // route is taken to be broken. It is removed from the node and the tries left are floods; the
  // reply to a flood teaches the node a fresh route.
  bool purge = m.flood == 0 && m.allowed > 0 && m.on_route >= m.allowed;
  _busy = true;
  std::string id = m.id;
  uint32_t serial = m.serial;
  if (purge) {
    m.purged = true;
    uint8_t key[32];
    memcpy(key, m.key, 32);
    std::string frame(1, (char)CMD_RESET_PATH);
    frame.append((const char*)key, 32);
    bool queued = _p.enqueue(frame, [this, id, serial, key](const std::vector<std::string>&) {
      _p.pathChanged(key);   // the reply is not looked at: the try goes on either way
      sendText(id, serial);
    });
    if (!queued) sendText(id, serial);
  } else {
    sendText(id, serial);
  }
  _dirty = true;
}

void WebOutbox::sendText(const std::string& id, uint32_t serial) {
  OutMsg* m = find(id);
  if (m == NULL || m->serial != serial || m->st != SENDING) { _busy = false; return; }
  std::string frame;
  frame.push_back((char)CMD_SEND_TXT_MSG);
  frame.push_back(0);   // plain text
  frame.push_back((char)m->attempt);
  for (int i = 0; i < 4; i++) frame.push_back((char)(m->ts >> (8 * i)));
  frame.append((const char*)m->key, 6);
  frame += m->text;
  bool queued = _p.enqueue(frame, [this, id, serial](const std::vector<std::string>& replies) { onSent(id, serial, replies); });
  if (!queued) {   // the service's queue is full: the same as a node that did not answer
    _busy = false;
    m->err = "The node refused the message";
    finish(*m, FAIL, _p.nowMs());
    line(*m);
  }
}

void WebOutbox::onSent(const std::string& id, uint32_t serial, const std::vector<std::string>& replies) {
  _busy = false;
  OutMsg* m = find(id);
  const std::string* r = replies.empty() ? NULL : &replies[0];
  bool sent = r != NULL && r->size() >= 10 && (uint8_t)(*r)[0] == RESP_CODE_SENT;
  uint32_t code = 0, est = 0;
  if (sent) {
    const uint8_t* b = (const uint8_t*)r->data();
    code = le32(b + 2);
    est = le32(b + 6);
    pushRing(code);   // the node has it in its table whatever became of the message meanwhile
  }
  if (m == NULL) return;
  if (sent) addCode(*m, code);
  if (m->serial != serial || m->st != SENDING) return;   // cancelled, or confirmed by an earlier try, meanwhile

  uint64_t now = _p.nowMs();
  if (!sent) {
    bool unknown = r != NULL && r->size() >= 2 && (uint8_t)(*r)[0] == RESP_CODE_ERR && (uint8_t)(*r)[1] == ERR_NOT_FOUND;
    m->err = unknown ? "Contact is not known to the node" : "The node refused the message";
    finish(*m, FAIL, now);
    line(*m);
    return;
  }
  m->flood = (uint8_t)(*r)[1] == 1 ? 1 : 0;
  if (m->flood) m->floods++; else m->on_route++;
  m->ack = code;
  uint64_t wait = (uint64_t)est + 1000;
  if (m->flood && wait < FLOOD_MIN_WAIT_MS) wait = FLOOD_MIN_WAIT_MS;
  if (wait > MAX_WAIT_MS) wait = MAX_WAIT_MS;
  m->wait_ms = wait;
  m->due_ms = now + wait;
  m->st = SENT;
  line(*m);
}

void WebOutbox::timedOut(OutMsg& m, uint64_t now) {
  // what is left to try: floods up to their limit; along a route, the allowed tries and then the floods
  // (with the fallback turned off, three tries along the route and no more)
  bool more = m.flood == 1 ? m.floods < (m.purged ? FLOODS_AFTER_PURGE : 3u)
                           : (m.allowed > 0 || m.on_route < ROUTE_TRIES_NO_FALLBACK);
  if ((unsigned)m.attempt + 1 >= MAX_TRIES) more = false;
  if (more) {
    m.attempt++;
    m.st = QUEUED;   // keeps its place among the live messages
    m.due_ms = 0;
  } else {
    finish(m, FAIL, now);
  }
  line(m);
}

// ---------------------------------------------------------------- the file

std::string WebOutbox::serialize() const {
  uint64_t now = _p.nowMs(), wall = _p.wallMs();
  JsonDocument d;
  d["v"] = 1;
  JsonArray items = d["items"].to<JsonArray>();
  for (auto& m : _items) {
    JsonObject o = items.add<JsonObject>();
    o["id"] = m.id;
    o["cid"] = m.cid;
    o["kind"] = "dm";
    o["t"] = m.text;
    o["ts"] = m.ts;
    o["attempt"] = m.attempt;
    o["st"] = stName(m.st);
    o["flood"] = m.flood;
    o["on_route"] = m.on_route;
    o["floods"] = m.floods;
    o["purged"] = m.purged;
    o["late"] = m.late;
    o["cancelled"] = m.cancelled;
    o["err"] = m.err;
    o["ack"] = m.ack;
    JsonArray acks = o["acks"].to<JsonArray>();
    for (auto& a : m.acks) {
      JsonArray p = acks.add<JsonArray>();
      p.add(a.code);
      p.add(a.wall_ms);
    }
    o["trip"] = m.trip;
    o["allowed"] = m.allowed;
    o["slot"] = m.slot;
    o["wait"] = m.wait_ms;
    o["due"] = m.st == SENT ? wall + since(m.due_ms, now) : 0;
    o["final"] = (m.st == OK || m.st == FAIL) ? wall - std::min(sinceS((int64_t)now, m.final_ms), wall) : 0;
  }
  std::string out;
  serializeJson(d, out);
  return out;
}

bool WebOutbox::load(const std::string& json) {
  JsonDocument d;
  if (deserializeJson(d, json) != DeserializationError::Ok) return false;
  if (!d["v"].is<int>() || d["v"].as<int>() != 1 || !d["items"].is<JsonArray>()) return false;
  uint64_t now = _p.nowMs(), wall = _p.wallMs();
  std::deque<OutMsg> items;
  for (JsonObject o : d["items"].as<JsonArray>()) {
    OutMsg m;
    m.id = o["id"] | "";
    m.cid = o["cid"] | "";
    m.text = o["t"] | "";
    if (!validId(m.id) || !validCid(m.cid) || m.text.empty() || m.text.size() > MAX_TEXT) continue;
    keyFromCid(m.cid, m.key);
    m.ts = o["ts"] | 0u;
    m.attempt = (uint8_t)(o["attempt"] | 0);
    std::string st = o["st"] | "fail";
    m.flood = (int8_t)(o["flood"] | -1);
    if (m.flood < -1 || m.flood > 1) m.flood = -1;
    m.on_route = (uint8_t)(o["on_route"] | 0);
    m.floods = (uint8_t)(o["floods"] | 0);
    m.purged = o["purged"] | false;
    m.late = o["late"] | false;
    m.cancelled = o["cancelled"] | false;
    m.err = o["err"] | "";
    m.ack = o["ack"] | 0u;
    m.trip = o["trip"] | 0u;
    m.allowed = (uint8_t)(o["allowed"] | 0);
    m.slot = o["slot"] | false;
    m.wait_ms = o["wait"] | (uint64_t)0;
    if (m.wait_ms > MAX_WAIT_MS) m.wait_ms = MAX_WAIT_MS;
    for (JsonArray p : o["acks"].as<JsonArray>()) {
      Ack a;
      a.code = p[0] | 0u;
      a.wall_ms = p[1] | (uint64_t)0;
      // a clock that stepped back since must not make a try look as if it was sent in the future
      a.mono_ms = (int64_t)now - (int64_t)std::min<uint64_t>(since(wall, a.wall_ms), MAX_WAIT_MS * 6);
      if (a.code) m.acks.push_back(a);
    }
    m.order = _next_order++;
    if (st == "sent") {
      m.st = SENT;
      // what is left of the wait: never longer than the wait itself (the clock may have stepped back)
      // and never negative (a wait that ended while the service was down is over at once)
      uint64_t due = o["due"] | (uint64_t)0;
      uint64_t left = since(due, wall);
      if (left > m.wait_ms) left = m.wait_ms;
      m.due_ms = now + left;
    } else if (st == "ok" || st == "fail") {
      m.st = st == "ok" ? OK : FAIL;
      uint64_t fin = o["final"] | (uint64_t)0;
      uint64_t age = std::min<uint64_t>(since(wall, fin), LATE_WINDOW_MS);
      if (age >= LATE_WINDOW_MS) continue;   // its late window is over
      m.final_ms = (int64_t)now - (int64_t)age;
      m.slot = false;
    } else {
      m.st = QUEUED;   // it was being handed to the node when the service stopped: send that try again
    }
    items.push_back(m);
  }
  _items.swap(items);
  _codes.clear();
  _over_codes.clear();
  for (auto& m : _items) {
    for (auto& a : m.acks) _codes[a.code] = m.id;
    if (m.st == OK || m.st == FAIL) for (auto& a : m.acks) _over_codes.push_back(std::make_pair(a.code, m.id));
  }
  trimOverCodes();
  _dirty = true;   // the file is rewritten once, which also drops what was skipped
  return true;
}

void WebOutbox::reconcile(const std::function<bool(const std::string& id, std::string& state)>& state) {
  uint64_t now = _p.nowMs();
  for (auto& m : _items) {
    if (m.st == OK || m.st == FAIL) continue;
    std::string st;
    if (!state(m.id, st)) continue;
    if (st == "ok") finish(m, OK, now);
    else if (st == "fail") finish(m, FAIL, now);
  }
}

bool WebOutbox::takeSave() {
  if (!_dirty) return false;
  uint64_t now = _p.nowMs();
  if (_saved_once && since(now, _last_save) < SAVE_EVERY_MS) return false;
  _saved_once = true;
  _last_save = now;
  _dirty = false;
  return true;
}

std::string WebOutbox::describe() const {
  uint64_t now = _p.nowMs();
  JsonDocument d;
  JsonArray items = d["items"].to<JsonArray>();
  for (auto& m : _items) {
    JsonObject o = items.add<JsonObject>();
    o["id"] = m.id;
    o["cid"] = m.cid;
    o["st"] = stName(m.st);
    o["attempt"] = m.attempt;
    o["flood"] = m.flood;
    o["on_route"] = m.on_route;
    o["floods"] = m.floods;
    o["purged"] = m.purged;
    o["ack"] = m.ack;
    o["due_in_ms"] = m.st == SENT ? since(m.due_ms, now) : 0;
  }
  JsonArray ring = d["ring"].to<JsonArray>();
  for (uint32_t c : _ring) ring.add(c);
  std::string out;
  serializeJson(d, out);
  return out;
}

#endif
