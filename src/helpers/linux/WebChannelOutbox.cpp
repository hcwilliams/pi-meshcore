#include "WebChannelOutbox.h"

#if defined(ARDULINUX_PLATFORM) || defined(LINUX_PLATFORM) || defined(MESHCORE_HOST_TEST)

#include <ArduinoJson.h>
#include <Utils.h>
#include <algorithm>
#include <string.h>

// companion protocol codes
static const uint8_t CMD_SEND_CHANNEL_TXT_MSG = 3;
static const uint8_t CMD_SEND_CHANNEL_DATA = 62;
static const uint8_t RESP_CODE_OK = 0;

// (needed where one of these is passed by reference: a pre-C++17 static member has to be defined too)
const size_t   WebChannelOutbox::MAX_ACTIVE;
const size_t   WebChannelOutbox::MAX_WATCHES;
const size_t   WebChannelOutbox::MAX_TEXT;
const unsigned WebChannelOutbox::MAX_SENDS;
const uint64_t WebChannelOutbox::LISTEN_MS;
const uint64_t WebChannelOutbox::FAIL_KEEP_MS;
const uint64_t WebChannelOutbox::SAVE_EVERY_MS;
const size_t   WebChannelOutbox::MAX_PACKET_TEXT;
const uint16_t WebChannelOutbox::DATA_TYPE_MCO;
const size_t   WebChannelOutbox::MAX_DATA;

WebChannelOutbox::OutMsg::OutMsg()
    : dt(0), ts(0), st(QUEUED), sends(0), quiet(false), cancelled(false), due_ms(0), final_ms(0), order(0), slot(false), serial(0) {}

// ---------------------------------------------------------------- helpers

static bool isHexRange(const std::string& s, size_t from, size_t n) {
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

static bool bytesOf(const std::string& hex, uint8_t* out, size_t n) {
  if (hex.size() != n * 2) return false;
  for (size_t i = 0; i < n; i++) {
    char h[3] = { hex[i * 2], hex[i * 2 + 1], 0 };
    char* end = NULL;
    out[i] = (uint8_t)strtoul(h, &end, 16);
    if (end != h + 2) return false;
  }
  return true;
}

static uint32_t clamp32(uint64_t v) { return v > 0xFFFFFFFFULL ? 0xFFFFFFFFU : (uint32_t)v; }
static uint64_t since(uint64_t now, uint64_t then) { return now > then ? now - then : 0; }
static uint64_t sinceS(int64_t now, int64_t then) { return now > then ? (uint64_t)(now - then) : 0; }

static bool validId(const std::string& id) { return isHexRange(id, 0, 12); }

bool WebChannelOutbox::validCid(const std::string& cid) {
  return cid.size() == 35 && cid[0] == 'c' && cid[1] == 'h' && cid[2] == ':' && isHexRange(cid, 3, 32);
}

WebChannelOutbox::WebChannelOutbox(Port& port)
    : _p(port), _next_order(1), _next_serial(1), _dirty(false), _saved_once(false), _last_save(0) {}

WebChannelOutbox::OutMsg* WebChannelOutbox::find(const std::string& id) {
  for (auto& m : _items) if (m.id == id) return &m;
  return NULL;
}
const WebChannelOutbox::OutMsg* WebChannelOutbox::find(const std::string& id) const {
  for (auto& m : _items) if (m.id == id) return &m;
  return NULL;
}

void WebChannelOutbox::erase(const std::string& id) {
  for (size_t i = 0; i < _items.size(); i++) {
    if (_items[i].id == id) { _items.erase(_items.begin() + i); _dirty = true; return; }
  }
}

size_t WebChannelOutbox::activeCount() const {
  size_t n = 0;
  for (auto& m : _items) if (m.st != FAIL && m.st != DONE) n++;
  return n;
}

size_t WebChannelOutbox::watchCount() const {
  size_t n = 0;
  for (auto& m : _items) if (m.slot && m.st != FAIL && m.st != DONE) n++;
  return n;
}

// strict UTF-8 (what a browser's TextDecoder with fatal: true accepts): no overlong forms, no surrogates, nothing above U+10FFFF
static bool validUtf8(const uint8_t* p, size_t n) {
  size_t i = 0;
  while (i < n) {
    uint8_t c = p[i];
    if (c < 0x80) { i++; continue; }
    size_t more;
    uint32_t cp, min;
    if (c >= 0xC2 && c <= 0xDF) { more = 1; cp = c & 0x1F; min = 0x80; }
    else if (c >= 0xE0 && c <= 0xEF) { more = 2; cp = c & 0x0F; min = 0x800; }
    else if (c >= 0xF0 && c <= 0xF4) { more = 3; cp = c & 0x07; min = 0x10000; }
    else return false;
    if (i + more >= n) return false;   // truncated
    for (size_t k = 1; k <= more; k++) {
      if ((p[i + k] & 0xC0) != 0x80) return false;
      cp = (cp << 6) | (p[i + k] & 0x3F);
    }
    if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
    i += more + 1;
  }
  return true;
}

// A picture's application data: lower-case hex, 1..MAX_DATA bytes, an MCO Advanced envelope of an MCOimg v3 body:
// name length (LEB128, shortest form, at most 5 bytes), the name (UTF-8), the subtype byte 0x13, a body of at least 4 bytes.
bool WebChannelOutbox::checkData(uint16_t data_type, const std::string& data_hex, std::string* raw) {
  if (data_type != DATA_TYPE_MCO) return false;
  if (data_hex.empty() || data_hex.size() % 2 != 0 || data_hex.size() > 2 * MAX_DATA || !isHexRange(data_hex, 0, data_hex.size())) return false;
  std::string b;
  for (size_t i = 0; i < data_hex.size(); i += 2) {
    uint8_t v;
    if (!bytesOf(data_hex.substr(i, 2), &v, 1)) return false;
    b.push_back((char)v);
  }
  const uint8_t* p = (const uint8_t*)b.data();
  size_t n = b.size(), i = 0;
  uint64_t name_len = 0;
  for (;; i++) {
    if (i >= n || i >= 5) return false;
    name_len |= (uint64_t)(p[i] & 0x7F) << (7 * i);
    if (!(p[i] & 0x80)) {
      if (i > 0 && p[i] == 0) return false;   // not the shortest form
      i++;
      break;
    }
  }
  if (name_len > n || i + name_len + 1 + 4 > n) return false;
  if (!validUtf8(p + i, (size_t)name_len)) return false;
  if (p[i + name_len] != 0x13) return false;
  if (raw) *raw = b;
  return true;
}

// ---------------------------------------------------------------- the packet

// Exactly what BaseChatMesh::sendGroupMessage and Mesh::createGroupDatagram make: the first byte of
// the channel's hash, then the MAC and the AES-encrypted "timestamp (4, LE), 0, 'name: text'", the
// text cut so that "name: " and text together stay within MAX_TEXT_LEN.
std::string WebChannelOutbox::expectedPayload(const uint8_t secret16[16], uint32_t ts, const std::string& name, const std::string& text) {
  uint8_t secret[32];
  memset(secret, 0, sizeof(secret));
  memcpy(secret, secret16, 16);   // (the node keeps a 128-bit channel key zero-padded to 32 bytes)

  uint8_t plain[5 + MAX_PACKET_TEXT + 32];
  memset(plain, 0, sizeof(plain));
  for (int i = 0; i < 4; i++) plain[i] = (uint8_t)(ts >> (8 * i));
  plain[4] = 0;   // TXT_TYPE_PLAIN
  std::string who = name.substr(0, strlen(name.c_str()));   // the node copes with it as a C string
  std::string prefix = who.substr(0, 31) + ": ";   // (the node's name holds at most 31 bytes)
  size_t text_len = text.size();
  if (text_len + prefix.size() > MAX_PACKET_TEXT) text_len = MAX_PACKET_TEXT - prefix.size();
  memcpy(plain + 5, prefix.data(), prefix.size());
  memcpy(plain + 5 + prefix.size(), text.data(), text_len);
  int plain_len = (int)(5 + prefix.size() + text_len);

  uint8_t hash[1];
  mesh::Utils::sha256(hash, sizeof(hash), secret16, 16);
  uint8_t out[1 + 2 + 5 + MAX_PACKET_TEXT + 32 + 32];
  memset(out, 0, sizeof(out));
  out[0] = hash[0];
  int n = mesh::Utils::encryptThenMAC(secret, out + 1, plain, plain_len);
  return std::string((const char*)out, 1 + (size_t)n);
}

// What BaseChatMesh::sendGroupData and Mesh::createGroupDatagram make: the channel hash, then the MAC and the AES-encrypted
// "data type (LE), length, data". There is no timestamp: the same data in the same channel is the same packet.
std::string WebChannelOutbox::expectedDataPayload(const uint8_t secret16[16], uint16_t data_type, const std::string& data) {
  uint8_t secret[32];
  memset(secret, 0, sizeof(secret));
  memcpy(secret, secret16, 16);
  size_t n = std::min(data.size(), MAX_DATA);
  uint8_t plain[3 + MAX_DATA + 16];
  memset(plain, 0, sizeof(plain));
  plain[0] = (uint8_t)(data_type & 0xFF);
  plain[1] = (uint8_t)(data_type >> 8);
  plain[2] = (uint8_t)n;
  memcpy(plain + 3, data.data(), n);
  uint8_t hash[1];
  mesh::Utils::sha256(hash, sizeof(hash), secret16, 16);
  uint8_t out[1 + 2 + 3 + MAX_DATA + 32 + 32];
  memset(out, 0, sizeof(out));
  out[0] = hash[0];
  int len = mesh::Utils::encryptThenMAC(secret, out + 1, plain, (int)(3 + n));
  return std::string((const char*)out, 1 + (size_t)len);
}

// ---------------------------------------------------------------- history lines

std::string WebChannelOutbox::lineText(const OutMsg& m) const {
  JsonDocument d;
  d["c"] = m.cid;
  JsonObject o = d["m"].to<JsonObject>();
  o["id"] = m.id;
  o["d"] = "o";
  o["t"] = m.text;
  o["ts"] = m.ts;
  o["ob"] = 1;
  o["attempt"] = 0;
  o["st"] = (m.st == QUEUED || m.st == SENDING) ? "sending" : m.st == FAIL ? "fail" : "chsent";
  if (m.sends) o["sends"] = m.sends; else o["sends"] = nullptr;
  if (!m.relays.empty()) o["rep"] = (unsigned)m.relays.size(); else o["rep"] = nullptr;
  if (m.quiet) o["quiet"] = 1; else o["quiet"] = nullptr;
  if (!m.err.empty()) o["err"] = m.err; else o["err"] = nullptr;
  if (m.dt) {   // a picture: every line of it carries the data type and the data
    o["dt"] = m.dt;
    o["data"] = hexOf((const uint8_t*)m.data.data(), m.data.size());
  }
  std::string out;
  serializeJson(d, out);
  return out;
}

void WebChannelOutbox::line(const OutMsg& m) {
  _p.history(lineText(m));
  _dirty = true;
}

// ---------------------------------------------------------------- the page's requests

WebChannelOutbox::Status WebChannelOutbox::add(const std::string& id, const std::string& cid, const std::string& text, uint32_t* first_seq) {
  if (!validId(id) || !validCid(cid) || text.empty() || text.size() > MAX_TEXT || text.find('\0') != std::string::npos) return CH_BAD;
  if (find(id) != NULL) return CH_DUP;
  if (_p.channelIndex(cid.substr(3)) < 0) return CH_NO_CHANNEL;
  if (activeCount() >= MAX_ACTIVE) return CH_FULL;
  OutMsg m;
  m.id = id;
  m.cid = cid;
  m.secret = cid.substr(3);
  m.text = text;
  m.ts = clamp32(_p.wallMs() / 1000);
  m.order = _next_order++;
  m.serial = _next_serial++;
  _items.push_back(m);
  uint32_t s = _p.history(lineText(_items.back()));
  if (first_seq) *first_seq = s;
  _dirty = true;
  return CH_OK;
}

WebChannelOutbox::Status WebChannelOutbox::addData(const std::string& id, const std::string& cid, uint16_t data_type, const std::string& data_hex, uint32_t* first_seq) {
  std::string raw;
  if (!validId(id) || !validCid(cid) || !checkData(data_type, data_hex, &raw)) return CH_BAD;
  if (find(id) != NULL) return CH_DUP;
  if (_p.channelIndex(cid.substr(3)) < 0) return CH_NO_CHANNEL;
  if (activeCount() >= MAX_ACTIVE) return CH_FULL;
  OutMsg m;
  m.id = id;
  m.cid = cid;
  m.secret = cid.substr(3);
  m.dt = data_type;
  m.data = raw;
  m.ts = clamp32(_p.wallMs() / 1000);
  m.order = _next_order++;
  m.serial = _next_serial++;
  _items.push_back(m);
  uint32_t s = _p.history(lineText(_items.back()));
  if (first_seq) *first_seq = s;
  _dirty = true;
  return CH_OK;
}

WebChannelOutbox::Status WebChannelOutbox::retry(const std::string& id, const std::string& cid, const std::string& text, uint32_t* first_seq) {
  OutMsg* m = find(id);
  if (m == NULL) {
    if (cid.empty() && text.empty()) return CH_NOT_FOUND;
    if (!validId(id) || !validCid(cid) || text.empty() || text.size() > MAX_TEXT || text.find('\0') != std::string::npos) return CH_BAD;
    if (_p.channelIndex(cid.substr(3)) < 0) return CH_NO_CHANNEL;
    if (activeCount() >= MAX_ACTIVE) return CH_FULL;
    // a message the page sent itself, or one that left the outbox long ago: adopt it
    OutMsg n;
    n.id = id;
    n.cid = cid;
    n.secret = cid.substr(3);
    n.text = text;
    n.st = FAIL;
    _items.push_back(n);
    m = &_items.back();
  } else if (m->st != FAIL) {
    return CH_CONFLICT;
  } else if (_p.channelIndex(m->secret) < 0) {
    return CH_NO_CHANNEL;
  } else if (activeCount() >= MAX_ACTIVE) {
    return CH_FULL;
  }
  return restart(m, first_seq);
}

WebChannelOutbox::Status WebChannelOutbox::retryData(const std::string& id, const std::string& cid, uint16_t data_type, const std::string& data_hex, uint32_t* first_seq) {
  if (find(id) != NULL) return retry(id, "", "", first_seq);   // one the outbox holds: as for a text
  if (cid.empty() && data_hex.empty()) return CH_NOT_FOUND;
  std::string raw;
  if (!validId(id) || !validCid(cid) || !checkData(data_type, data_hex, &raw)) return CH_BAD;
  if (_p.channelIndex(cid.substr(3)) < 0) return CH_NO_CHANNEL;
  if (activeCount() >= MAX_ACTIVE) return CH_FULL;
  OutMsg n;
  n.id = id;
  n.cid = cid;
  n.secret = cid.substr(3);
  n.dt = data_type;
  n.data = raw;
  n.st = FAIL;
  _items.push_back(n);
  return restart(&_items.back(), first_seq);
}

WebChannelOutbox::Status WebChannelOutbox::restart(OutMsg* m, uint32_t* first_seq) {
  std::string id = m->id;
  m->ts = clamp32(_p.wallMs() / 1000);
  m->sends = 0;
  m->relays.clear();
  m->quiet = false;
  m->cancelled = false;
  m->err.clear();
  m->expected.clear();
  m->st = QUEUED;
  m->slot = false;
  m->due_ms = 0;
  m->order = _next_order++;
  m->serial = _next_serial++;
  // to the back of the line: it is a new submission
  OutMsg copy = *m;
  erase(id);
  _items.push_back(copy);
  uint32_t s = _p.history(lineText(_items.back()));
  if (first_seq) *first_seq = s;
  _dirty = true;
  return CH_OK;
}

WebChannelOutbox::Status WebChannelOutbox::cancel(const std::string& id) {
  OutMsg* m = find(id);
  if (m == NULL) return CH_NOT_FOUND;
  if (m->st == DONE || m->st == FAIL) return CH_CONFLICT;
  m->cancelled = true;
  m->serial = _next_serial++;   // an answer still on its way is no longer for this sending
  if (m->sends == 0) {
    m->err = "Cancelled";
    m->st = FAIL;
    m->slot = false;
    m->final_ms = (int64_t)_p.nowMs();
    line(*m);
  } else {
    // it went out at least once: it stays "sent", and nothing more happens to it (no resend, no verdict)
    std::string idc = m->id;
    m->st = DONE;
    m->slot = false;
    line(*m);
    erase(idc);
  }
  _dirty = true;
  return CH_OK;
}

void WebChannelOutbox::dropConversation(const std::string& cid) {
  for (size_t i = 0; i < _items.size(); ) {
    if (_items[i].cid == cid) { _items.erase(_items.begin() + i); _dirty = true; }
    else i++;
  }
}

// ---------------------------------------------------------------- watching

// packet layout: header, [4 bytes of transport codes], path length, path, payload
void WebChannelOutbox::onRxPacket(const uint8_t* raw, size_t len, bool loopback) {
  if (loopback || len < 2 || _items.empty()) return;   // the repeater on this machine always passes it on: that says nothing about the mesh
  uint8_t route = raw[0] & 3, type = (raw[0] >> 2) & 15;
  if ((type != 5 && type != 6) || route > 1) return;   // a group text or group data, sent as a flood
  size_t i = 1;
  if (route == 0) i += 4;
  if (i >= len) return;
  size_t hops = raw[i] & 63, size = (size_t)(raw[i] >> 6) + 1;
  i++;
  if (hops == 0 || i + hops * size > len) return;
  const uint8_t* path = raw + i;
  const uint8_t* payload = path + hops * size;
  size_t n = len - i - hops * size;
  std::string tag = hexOf(path + (hops - 1) * size, size);   // the repeater that sent this copy
  for (auto& m : _items) {
    if (m.st == FAIL || m.st == DONE || m.expected.empty() || m.expected.size() != n) continue;
    if (type != (m.dt ? 6 : 5)) continue;   // a text is a group text, a picture group data
    if (memcmp(m.expected.data(), payload, n) != 0) continue;
    if (std::find(m.relays.begin(), m.relays.end(), tag) != m.relays.end()) continue;
    m.relays.push_back(tag);
    m.quiet = false;
    line(m);
  }
}

void WebChannelOutbox::fail(OutMsg& m, const std::string& why) {
  m.err = why;
  m.st = FAIL;
  m.slot = false;
  m.final_ms = (int64_t)_p.nowMs();
  line(m);
}

// Listening is finished: the message stays as it is ("sent", heard passing on or not).
void WebChannelOutbox::over(OutMsg& m, bool quiet) {
  std::string id = m.id;
  m.quiet = quiet && m.relays.empty();
  m.st = DONE;
  m.slot = false;
  line(m);
  erase(id);
}

void WebChannelOutbox::startSend(OutMsg& m) {
  std::string name;
  if (m.dt == 0 && !_p.selfName(name)) return;   // the node's name is not known yet: stays queued (a datagram carries its own)
  int idx = _p.channelIndex(m.secret);
  if (idx < 0) {   // the slot was cleared or given another channel since
    if (m.sends == 0) fail(m, "That channel is not on the node");
    else over(m, true);
    return;
  }
  uint8_t secret[16];
  if (!bytesOf(m.secret, secret, 16)) { fail(m, "Bad channel"); return; }
  m.expected = m.dt ? _p.groupDataPayload(secret, m.dt, m.data) : _p.groupPayload(secret, m.ts, name, m.text);
  m.slot = true;
  m.st = SENDING;
  m.serial = _next_serial++;
  _dirty = true;
  std::string frame;
  if (m.dt) {
    frame.push_back((char)CMD_SEND_CHANNEL_DATA);
    frame.push_back((char)idx);
    frame.push_back((char)0xFF);   // flood
    frame.push_back((char)(m.dt & 0xFF));
    frame.push_back((char)(m.dt >> 8));
    frame += m.data;
  } else {
    frame.push_back((char)CMD_SEND_CHANNEL_TXT_MSG);
    frame.push_back(0);   // plain text
    frame.push_back((char)idx);
    for (int i = 0; i < 4; i++) frame.push_back((char)(m.ts >> (8 * i)));
    frame += m.text;
  }
  std::string id = m.id;
  uint32_t serial = m.serial;
  bool queued = _p.enqueue(frame, [this, id, serial](const std::vector<std::string>& replies) { onSent(id, serial, replies); });
  if (!queued) {
    if (m.sends == 0) fail(m, "The node refused the message");
    else over(m, true);
  }
}

void WebChannelOutbox::onSent(const std::string& id, uint32_t serial, const std::vector<std::string>& replies) {
  OutMsg* m = find(id);
  if (m == NULL || m->serial != serial || m->st != SENDING) return;   // cancelled meanwhile
  bool ok = !replies.empty() && !replies[0].empty() && (uint8_t)replies[0][0] == RESP_CODE_OK;
  if (ok) {
    m->sends++;
    m->st = LISTEN;
    m->due_ms = _p.nowMs() + LISTEN_MS;
    line(*m);
    if (m->dt) _p.ownDatagram(m->cid, hexOf((const uint8_t*)m->data.data(), m->data.size()));   // (a copy heard back is not a message received)
  } else if (m->sends == 0) {
    fail(*m, "The node refused the message");
  } else {
    over(*m, true);   // only a first sending that fails means it did not go out: a repeat that fails leaves it sent
  }
}

// Called every pass of the service loop.
void WebChannelOutbox::tick() {
  if (_items.empty()) return;
  uint64_t now = _p.nowMs();

  std::vector<std::string> ids;
  for (auto& m : _items) ids.push_back(m.id);
  for (auto& id : ids) {
    OutMsg* m = find(id);
    if (m == NULL) continue;
    if (m->st == LISTEN && now >= m->due_ms) {
      // nobody was heard passing it on: send it again, if the channel is still there
      if (m->relays.empty() && m->sends < MAX_SENDS && _p.channelIndex(m->secret) >= 0) {
        m->st = QUEUED;   // keeps its watch
        _dirty = true;
      } else {
        over(*m, true);
      }
    } else if (m->st == FAIL && sinceS((int64_t)now, m->final_ms) >= FAIL_KEEP_MS) {
      erase(id);
    }
  }

  size_t live = watchCount();
  ids.clear();
  for (auto& m : _items) if (m.st == QUEUED) ids.push_back(m.id);
  for (auto& id : ids) {
    OutMsg* m = find(id);
    if (m == NULL || m->st != QUEUED) continue;
    if (!m->slot && live >= MAX_WATCHES) continue;   // waits for a watch, in the order submitted
    bool had = m->slot;
    startSend(*m);
    OutMsg* after = find(id);
    if (after != NULL && after->slot && !had) live++;
  }
}

// ---------------------------------------------------------------- the file

static const char* stFile(WebChannelOutbox::St st) {
  switch (st) {
    case WebChannelOutbox::QUEUED: return "queued";
    case WebChannelOutbox::SENDING: return "sending";
    case WebChannelOutbox::LISTEN: return "listen";
    case WebChannelOutbox::DONE: return "done";
    default: return "fail";
  }
}

std::string WebChannelOutbox::serialize() const {
  uint64_t now = _p.nowMs(), wall = _p.wallMs();
  JsonDocument d;
  d["v"] = 1;
  JsonArray items = d["items"].to<JsonArray>();
  for (auto& m : _items) {
    JsonObject o = items.add<JsonObject>();
    o["id"] = m.id;
    o["cid"] = m.cid;
    o["kind"] = "ch";
    o["t"] = m.text;
    if (m.dt) {
      o["dt"] = m.dt;
      o["data"] = hexOf((const uint8_t*)m.data.data(), m.data.size());
    }
    o["ts"] = m.ts;
    o["st"] = stFile(m.st);
    o["sends"] = m.sends;
    JsonArray rel = o["relays"].to<JsonArray>();
    for (auto& r : m.relays) rel.add(r);
    o["quiet"] = m.quiet;
    o["cancelled"] = m.cancelled;
    o["err"] = m.err;
    o["exp"] = hexOf((const uint8_t*)m.expected.data(), m.expected.size());
    o["slot"] = m.slot;
    o["due"] = m.st == LISTEN ? wall + since(m.due_ms, now) : 0;
    o["final"] = m.st == FAIL ? wall - std::min(sinceS((int64_t)now, m.final_ms), wall) : 0;
  }
  std::string out;
  serializeJson(d, out);
  return out;
}

bool WebChannelOutbox::load(const std::string& json) {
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
    if (!o["dt"].isNull()) {   // a picture
      std::string hex = o["data"] | "";
      m.dt = (uint16_t)(o["dt"] | 0);
      if (!validId(m.id) || !validCid(m.cid) || !m.text.empty() || !checkData(m.dt, hex, &m.data)) continue;
    } else if (!validId(m.id) || !validCid(m.cid) || m.text.empty() || m.text.size() > MAX_TEXT) continue;
    m.secret = m.cid.substr(3);
    m.ts = o["ts"] | 0u;
    m.sends = (uint8_t)(o["sends"] | 0);
    for (JsonVariant r : o["relays"].as<JsonArray>()) { std::string t = r | ""; if (!t.empty()) m.relays.push_back(t); }
    m.quiet = o["quiet"] | false;
    m.cancelled = o["cancelled"] | false;
    m.err = o["err"] | "";
    std::string exp = o["exp"] | "";
    if (exp.size() % 2 == 0 && exp.size() <= 2 * 512) {
      for (size_t i = 0; i + 1 < exp.size(); i += 2) {
        uint8_t b;
        if (!bytesOf(exp.substr(i, 2), &b, 1)) { m.expected.clear(); break; }
        m.expected.push_back((char)b);
      }
    }
    m.slot = o["slot"] | false;
    m.order = _next_order++;
    m.serial = _next_serial++;
    std::string st = o["st"] | "fail";
    if (st == "listen") {
      m.st = LISTEN;
      uint64_t due = o["due"] | (uint64_t)0;
      uint64_t left = since(due, wall);
      if (left > LISTEN_MS) left = LISTEN_MS;   // (the clock may have stepped back)
      m.due_ms = now + left;
    } else if (st == "fail") {
      m.st = FAIL;
      uint64_t fin = o["final"] | (uint64_t)0;
      uint64_t age = std::min<uint64_t>(since(wall, fin), FAIL_KEEP_MS);
      if (age >= FAIL_KEEP_MS) continue;
      m.final_ms = (int64_t)now - (int64_t)age;
      m.slot = false;
    } else if (st == "done") {
      continue;
    } else {
      m.st = QUEUED;   // it was being handed to the node when the service stopped: send it again (the same packet)
    }
    items.push_back(m);
  }
  _items.swap(items);
  _dirty = true;   // rewritten once, which also drops what was skipped
  return true;
}

void WebChannelOutbox::reconcile(const std::function<bool(const std::string& id, std::string& state)>& state) {
  uint64_t now = _p.nowMs();
  for (auto& m : _items) {
    if (m.st == FAIL) continue;
    std::string st;
    if (!state(m.id, st)) continue;
    if (st == "fail") { m.st = FAIL; m.slot = false; m.final_ms = (int64_t)now; _dirty = true; }
  }
}

bool WebChannelOutbox::takeSave() {
  if (!_dirty) return false;
  uint64_t now = _p.nowMs();
  if (_saved_once && since(now, _last_save) < SAVE_EVERY_MS) return false;
  _saved_once = true;
  _last_save = now;
  _dirty = false;
  return true;
}

std::string WebChannelOutbox::describe() const {
  uint64_t now = _p.nowMs();
  JsonDocument d;
  JsonArray items = d.to<JsonArray>();
  for (auto& m : _items) {
    JsonObject o = items.add<JsonObject>();
    o["id"] = m.id;
    o["cid"] = m.cid;
    o["st"] = stFile(m.st);
    o["sends"] = m.sends;
    o["relays"] = (unsigned)m.relays.size();
    o["due_in_ms"] = m.st == LISTEN ? since(m.due_ms, now) : 0;
    o["payload"] = hexOf((const uint8_t*)m.expected.data(), m.expected.size());
  }
  std::string out;
  serializeJson(d, out);
  return out;
}

#endif
