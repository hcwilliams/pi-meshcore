#include "WebIncoming.h"

#if defined(ARDULINUX_PLATFORM) || defined(LINUX_PLATFORM) || defined(MESHCORE_HOST_TEST)

#include <ArduinoJson.h>
#include <algorithm>
#include <stdlib.h>
#include <string.h>

// companion protocol codes
static const uint8_t CMD_APP_START           = 1;
static const uint8_t CMD_GET_CONTACTS        = 4;
static const uint8_t CMD_SET_ADVERT_NAME     = 8;
static const uint8_t CMD_ADD_UPDATE_CONTACT  = 9;
static const uint8_t CMD_SYNC_NEXT_MESSAGE   = 10;
static const uint8_t CMD_REMOVE_CONTACT      = 15;
static const uint8_t CMD_IMPORT_CONTACT      = 18;
static const uint8_t CMD_DEVICE_QUERY        = 22;
static const uint8_t CMD_IMPORT_PRIVATE_KEY  = 24;
static const uint8_t CMD_GET_CONTACT_BY_KEY  = 30;
static const uint8_t CMD_GET_CHANNEL         = 31;
static const uint8_t CMD_SET_CHANNEL         = 32;
static const uint8_t RESP_CODE_OK            = 0;
static const uint8_t RESP_CODE_ERR           = 1;
static const uint8_t RESP_CODE_CONTACTS_START = 2;
static const uint8_t RESP_CODE_CONTACT       = 3;
static const uint8_t RESP_CODE_END_OF_CONTACTS = 4;
static const uint8_t RESP_CODE_SELF_INFO     = 5;
static const uint8_t RESP_CODE_CONTACT_MSG   = 7;
static const uint8_t RESP_CODE_CHANNEL_MSG   = 8;
static const uint8_t RESP_CODE_DEVICE_INFO   = 13;
static const uint8_t RESP_CODE_CONTACT_MSG_V3 = 16;
static const uint8_t RESP_CODE_CHANNEL_MSG_V3 = 17;
static const uint8_t RESP_CODE_CHANNEL_INFO  = 18;
static const uint8_t RESP_CODE_CHANNEL_DATA_RECV = 27;
static const uint8_t PUSH_ADVERT             = 0x80;
static const uint8_t PUSH_PATH_UPDATED       = 0x81;
static const uint8_t PUSH_NEW_ADVERT         = 0x8A;
static const uint8_t PUSH_CONTACT_DELETED    = 0x8F;
static const uint8_t PUSH_WEB_MSG_PATH       = 0xF0;
static const uint8_t PUSH_WEB_MSG_RX         = 0xF6;   // which antenna(s) heard it: src, main snr x4, Yagi snr x4, Yagi rssi

static const uint64_t START_RETRY_MS   = 5000;
static const uint64_t START_TIMEOUT_MS = 180000;
static const uint64_t STREAM_IDLE_MS   = 150000;
static const uint64_t FULL_DELAY_MS    = 5000;    // a full refresh waits this long after it was asked for
static const uint64_t FULL_EVERY_MS    = 60000;   // and does not happen more often than this
static const size_t   CONTACT_FRAME    = 148;     // CONTACT as the node writes it, with its last-modified time
static const size_t   MAX_NAME         = 31;
static const uint16_t DATA_TYPE_MCO_ADVANCED = 0x0120;   // channel datagrams of MCO Advanced (MCOimg pictures and more)
static const uint32_t DATAGRAM_COPY_S  = 300;     // the same datagram within this many seconds of one filed is a copy

const size_t   WebIncoming::KEEP_PER_CONV;
const uint64_t WebIncoming::POLL_MS;

static std::string hexOf(const uint8_t* p, size_t n) {
  static const char digits[] = "0123456789abcdef";
  std::string out;
  for (size_t i = 0; i < n; i++) { out.push_back(digits[p[i] >> 4]); out.push_back(digits[p[i] & 15]); }
  return out;
}

static bool bytesOfHex(const std::string& hex, uint8_t* out, size_t n) {
  if (hex.size() != n * 2) return false;
  for (size_t i = 0; i < n; i++) {
    char h[3] = { hex[i * 2], hex[i * 2 + 1], 0 };
    char* end = NULL;
    out[i] = (uint8_t)strtoul(h, &end, 16);
    if (end != h + 2) return false;
  }
  return true;
}

static uint32_t le32(const uint8_t* p) { return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

// a C string held in a field of n bytes
static std::string cstr(const uint8_t* p, size_t n) {
  size_t k = 0;
  while (k < n && p[k]) k++;
  return std::string((const char*)p, k);
}

static bool isMessageCode(uint8_t c) {
  return c == RESP_CODE_CONTACT_MSG || c == RESP_CODE_CHANNEL_MSG || c == RESP_CODE_CONTACT_MSG_V3 || c == RESP_CODE_CHANNEL_MSG_V3 ||
         c == RESP_CODE_CHANNEL_DATA_RECV;
}

// ================================================================ WebNodeCache

WebNodeCache::WebNodeCache(WebNodePort& port)
    : _p(port), _state(IDLE), _gen(0), _retry_at(0), _begin_at(0), _have_name(false), _max_channels(0), _streaming(false),
      _stream_last(0), _want_full(false), _full_running(false), _full_at(0), _full_next_ok(0), _key_busy(false), _chan_busy(false) {}

bool WebNodeCache::parseContact(const uint8_t* f, size_t len, std::string& key_hex, Contact& c) {
  if (len < 132) return false;
  key_hex = hexOf(f + 1, 32);
  c.type = f[33];
  c.name = cstr(f + 100, 32);
  return true;
}

int WebNodeCache::channelIndex(const std::string& secret_hex) const {
  for (size_t i = 0; i < _channels.size(); i++) {
    if (!_channels[i].name.empty() && _channels[i].secret == secret_hex) return (int)i;
  }
  return -1;
}

const WebNodeCache::Channel* WebNodeCache::channel(int idx) const {
  return idx >= 0 && (size_t)idx < _channels.size() ? &_channels[idx] : NULL;
}

const WebNodeCache::Contact* WebNodeCache::contactByPrefix(const std::string& prefix, std::string* key_hex) const {
  std::map<std::string, Contact>::const_iterator it = _contacts.lower_bound(prefix);
  if (it == _contacts.end() || it->first.compare(0, prefix.size(), prefix) != 0) return NULL;
  if (key_hex) *key_hex = it->first;
  return &it->second;
}

const WebNodeCache::Contact* WebNodeCache::contact(const std::string& key_hex) const {
  std::map<std::string, Contact>::const_iterator it = _contacts.find(key_hex);
  return it == _contacts.end() ? NULL : &it->second;
}

size_t WebNodeCache::forwardersByPrefix(const std::string& prefix, std::string* first) const {
  size_t n = 0;
  for (std::map<std::string, Contact>::const_iterator it = _contacts.lower_bound(prefix);
       it != _contacts.end() && it->first.compare(0, prefix.size(), prefix) == 0; ++it) {
    if (it->second.type != 2 && it->second.type != 3) continue;   // repeaters and room servers relay packets
    if (n == 0 && first) *first = cname(it->second, it->first);
    n++;
  }
  return n;
}

void WebNodeCache::wantRefresh() {
  if (_want_full || _full_running) return;
  _want_full = true;
  _full_at = _p.nowMs() + FULL_DELAY_MS;
}

void WebNodeCache::put(const std::string& key_hex, const Contact& c) {
  _contacts[key_hex] = c;
  if (_streaming) _building[key_hex] = c;
}

void WebNodeCache::drop(const std::string& key_hex) {
  _contacts.erase(key_hex);
  if (_streaming) _building.erase(key_hex);
}

void WebNodeCache::failStart(const char* what) {
  _p.log(std::string("could not read ") + what + " from the node, trying again");
  _state = IDLE;
  _streaming = false;
  _full_running = false;
  _gen++;
  _retry_at = _p.nowMs() + START_RETRY_MS;
}

// The start-up sequence: the node's device info (which also makes its queued messages use the layout
// with SNR), its name, its channels one by one, then its contacts as a stream. Every step is a
// service command; the page's own start-up is answered in turn with them.
void WebNodeCache::begin() {
  _gen++;
  uint32_t gen = _gen;
  _state = DEVQ;
  _begin_at = _p.nowMs();
  _streaming = false;
  _full_running = false;
  std::string q;
  q.push_back((char)CMD_DEVICE_QUERY);
  q.push_back(3);
  bool queued = _p.enqueue(q, [this, gen](const std::vector<std::string>& r) {
    if (gen != _gen) return;
    if (r.empty() || r[0].size() < 4 || (uint8_t)r[0][0] != RESP_CODE_DEVICE_INFO) { failStart("the device details"); return; }
    _max_channels = (uint8_t)r[0][3];
    _state = APP;
    std::string a;
    a.push_back((char)CMD_APP_START);
    a.append(7, '\0');
    a += "meshcore-web";
    bool queued2 = _p.enqueue(a, [this, gen](const std::vector<std::string>& r2) {
      if (gen != _gen) return;
      if (r2.empty() || r2[0].size() < 58 || (uint8_t)r2[0][0] != RESP_CODE_SELF_INFO) { failStart("the node's name"); return; }
      _name = cstr((const uint8_t*)r2[0].data() + 58, r2[0].size() - 58).substr(0, MAX_NAME);
      _have_name = true;
      _state = CHAN;
      _channels.assign(_max_channels, Channel());
      readChannel(gen, 0);
    });
    if (!queued2) failStart("the node's name");
  });
  if (!queued) failStart("the device details");
}

void WebNodeCache::readChannel(uint32_t gen, unsigned idx) {
  if (idx >= _max_channels) {
    _state = CONTACTS;
    startStream(gen);
    return;
  }
  std::string f;
  f.push_back((char)CMD_GET_CHANNEL);
  f.push_back((char)idx);
  bool queued = _p.enqueue(f, [this, gen, idx](const std::vector<std::string>& r) {
    if (gen != _gen) return;
    if (r.empty()) { failStart("the channels"); return; }
    setChannel(idx, r);
    readChannel(gen, idx + 1);
  });
  if (!queued) failStart("the channels");
}

void WebNodeCache::setChannel(unsigned idx, const std::vector<std::string>& r) {
  if (idx >= _channels.size()) _channels.resize(idx + 1);
  Channel c;
  // CHANNEL_INFO: code, index, name (32), secret (16); an error means an empty slot
  if (!r.empty() && r[0].size() >= 50 && (uint8_t)r[0][0] == RESP_CODE_CHANNEL_INFO) {
    const uint8_t* b = (const uint8_t*)r[0].data();
    c.name = cstr(b + 2, 32);
    c.secret = hexOf(b + 34, 16);
  }
  _channels[idx] = c;
}

// Ask for the whole contact list: at start-up, and again when something suggests it has changed
void WebNodeCache::startStream(uint32_t gen) {
  bool startup = _state == CONTACTS;
  uint64_t now = _p.nowMs();
  if (!startup) {
    _full_running = true;
    _want_full = false;
    _full_next_ok = now + FULL_EVERY_MS;
  }
  bool queued = _p.enqueue(std::string(1, (char)CMD_GET_CONTACTS), [this, gen, startup](const std::vector<std::string>& r) {
    if (gen != _gen) return;
    if (r.empty() || r[0].empty() || (uint8_t)r[0][0] != RESP_CODE_CONTACTS_START) {
      if (startup) failStart("the contacts");
      else { _full_running = false; _want_full = true; _full_at = _p.nowMs() + FULL_DELAY_MS; }
      return;
    }
    _streaming = true;
    _building.clear();
    _stream_last = _p.nowMs();
  });
  if (!queued) {
    if (startup) failStart("the contacts"); else _full_running = false;
  }
}

void WebNodeCache::onStreamFrame(const std::string& f) {
  if (!_streaming || f.empty()) return;
  _stream_last = _p.nowMs();
  uint8_t code = (uint8_t)f[0];
  if (code == RESP_CODE_CONTACT) {
    std::string key;
    Contact c;
    if (parseContact((const uint8_t*)f.data(), f.size(), key, c)) _building[key] = c;
  } else if (code == RESP_CODE_END_OF_CONTACTS) {
    _contacts.swap(_building);
    _building.clear();
    _streaming = false;
    _full_running = false;
    if (_state == CONTACTS) _state = READY;
  }
}

void WebNodeCache::queueKey(const std::string& key_hex) {
  if (std::find(_key_q.begin(), _key_q.end(), key_hex) == _key_q.end()) _key_q.push_back(key_hex);
}

void WebNodeCache::onPush(const uint8_t* f, size_t len) {
  if (len < 1) return;
  if (f[0] == PUSH_NEW_ADVERT) {   // the whole contact, as in the list
    std::string key;
    Contact c;
    if (parseContact(f, len, key, c)) put(key, c);
  } else if ((f[0] == PUSH_ADVERT || f[0] == PUSH_PATH_UPDATED) && len >= 33) {
    queueKey(hexOf(f + 1, 32));   // what changed is looked up when there is time
  } else if (f[0] == PUSH_CONTACT_DELETED && len >= 33) {
    drop(hexOf(f + 1, 32));
  }
}

void WebNodeCache::onPageCommand(const std::string& cmd, const std::vector<std::string>& replies) {
  if (cmd.empty() || replies.empty() || replies[0].empty() || (uint8_t)replies[0][0] != RESP_CODE_OK) return;
  const uint8_t* b = (const uint8_t*)cmd.data();
  switch (b[0]) {
    case CMD_SET_ADVERT_NAME:
      if (cmd.size() >= 2) { _name = cstr(b + 1, std::min<size_t>(cmd.size() - 1, MAX_NAME)); _have_name = true; }
      break;
    case CMD_SET_CHANNEL:
      if (cmd.size() >= 2 && std::find(_chan_q.begin(), _chan_q.end(), (int)b[1]) == _chan_q.end()) _chan_q.push_back(b[1]);
      break;
    case CMD_REMOVE_CONTACT:
      if (cmd.size() >= 33) drop(hexOf(b + 1, 32));
      break;
    case CMD_ADD_UPDATE_CONTACT:
      if (cmd.size() >= 33) queueKey(hexOf(b + 1, 32));
      break;
    case CMD_IMPORT_CONTACT:
    case CMD_IMPORT_PRIVATE_KEY:
      wantRefresh();
      break;
    default:
      break;
  }
}

void WebNodeCache::tick() {
  uint64_t now = _p.nowMs();
  if (_state == IDLE) {
    if (now >= _retry_at) begin();
    return;
  }
  if (_state != READY) {
    if (now - _begin_at > START_TIMEOUT_MS || (_streaming && now - _stream_last > STREAM_IDLE_MS)) failStart("everything it needs");
    return;
  }
  if (_streaming && now - _stream_last > STREAM_IDLE_MS) {   // a refresh that never ended
    _streaming = false;
    _full_running = false;
  }
  uint32_t gen = _gen;
  if (!_key_busy && !_key_q.empty()) {
    std::string key = _key_q.front();
    _key_q.pop_front();
    uint8_t kb[32];
    if (bytesOfHex(key, kb, 32)) {
      std::string f;
      f.push_back((char)CMD_GET_CONTACT_BY_KEY);
      f.append((const char*)kb, 32);
      _key_busy = true;
      bool queued = _p.enqueue(f, [this, gen, key](const std::vector<std::string>& r) {
        _key_busy = false;
        if (gen != _gen || r.empty() || r[0].empty()) return;
        if ((uint8_t)r[0][0] == RESP_CODE_CONTACT) {
          std::string k;
          Contact c;
          if (parseContact((const uint8_t*)r[0].data(), r[0].size(), k, c)) put(k, c);
        } else if ((uint8_t)r[0][0] == RESP_CODE_ERR) {
          drop(key);
        }
      });
      if (!queued) _key_busy = false;
    }
  }
  if (!_chan_busy && !_chan_q.empty()) {
    unsigned idx = (unsigned)_chan_q.front();
    _chan_q.pop_front();
    std::string f;
    f.push_back((char)CMD_GET_CHANNEL);
    f.push_back((char)idx);
    _chan_busy = true;
    bool queued = _p.enqueue(f, [this, gen, idx](const std::vector<std::string>& r) {
      _chan_busy = false;
      if (gen != _gen || r.empty()) return;
      setChannel(idx, r);
    });
    if (!queued) _chan_busy = false;
  }
  if (_want_full && !_full_running && !_streaming && now >= _full_at && now >= _full_next_ok) startStream(gen);
}

// ================================================================ text

// UTF-8 as a browser's TextDecoder reads it (the WHATWG decoder): each maximal invalid sequence is
// one U+FFFD, and a leading byte-order mark is dropped.
std::string WebIncoming::decodeText(const uint8_t* p, size_t n) {
  static const char FFFD[] = "\xEF\xBF\xBD";
  std::string out;
  size_t i = 0;
  if (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) i = 3;
  unsigned needed = 0, seen = 0;
  uint8_t lower = 0x80, upper = 0xBF;
  size_t start = 0;
  while (i < n) {
    uint8_t b = p[i];
    if (needed == 0) {
      if (b <= 0x7F) { out.push_back((char)b); i++; }
      else if (b >= 0xC2 && b <= 0xDF) { needed = 1; start = i; i++; }
      else if (b >= 0xE0 && b <= 0xEF) { if (b == 0xE0) lower = 0xA0; if (b == 0xED) upper = 0x9F; needed = 2; start = i; i++; }
      else if (b >= 0xF0 && b <= 0xF4) { if (b == 0xF0) lower = 0x90; if (b == 0xF4) upper = 0x8F; needed = 3; start = i; i++; }
      else { out += FFFD; i++; }
    } else if (b < lower || b > upper) {
      needed = seen = 0; lower = 0x80; upper = 0xBF;
      out += FFFD;   // the byte is looked at again as the start of something new
    } else {
      lower = 0x80; upper = 0xBF;
      seen++;
      i++;
      if (seen == needed) { out.append((const char*)p + start, i - start); needed = seen = 0; }
    }
  }
  if (needed) out += FFFD;
  return out;
}

// The sender name of an MCO Advanced envelope: nameLen (varuint, at most 5 bytes, canonical), the name (valid
// UTF-8) and at least one more byte. false: not an envelope.
static bool envelopeName(const uint8_t* d, size_t n, std::string& name) {
  uint64_t len = 0;
  size_t k = 0;
  for (;; k++) {
    if (k >= 5 || k >= n) return false;
    len |= (uint64_t)(d[k] & 0x7F) << (7 * k);
    if (!(d[k] & 0x80)) { if (k > 0 && d[k] == 0) return false; k++; break; }
  }
  if (len + 1 > n - k) return false;
  std::string raw((const char*)d + k, (size_t)len);
  if (WebIncoming::decodeText(d + k, (size_t)len) != raw) return false;
  name = raw;
  return true;
}

// ================================================================ WebIncoming

WebIncoming::WebIncoming(WebNodePort& port, WebNodeCache& cache)
    : _p(port), _c(cache), _active(false), _want(false), _syncing(false), _next_poll(0) {}

// A key that says "this message is the same as that one": the sender tries again when our
// acknowledgement does not reach it, so one message can arrive several times with the same time and text.
static std::string messageKey(uint32_t ts, const std::string& from, const std::string& text) {
  return std::to_string(ts) + "\x1f" + from + "\x1f" + text;
}

bool WebIncoming::note(const std::string& cid, const std::string& key) {
  std::deque<std::string>& q = _keys[cid];
  if (std::find(q.begin(), q.end(), key) != q.end()) return false;
  q.push_back(key);
  while (q.size() > KEEP_PER_CONV) q.pop_front();
  return true;
}

// A datagram has no clock: the same application data in a channel within DATAGRAM_COPY_S of one filed is a copy.
bool WebIncoming::isDatagramCopy(const std::string& cid, const std::string& data_hex, uint32_t now_s) {
  std::map<std::string, std::deque<Datagram> >::iterator it = _dgrams.find(cid);
  if (it == _dgrams.end()) return false;
  for (size_t i = 0; i < it->second.size(); i++) {
    const Datagram& g = it->second[i];
    int64_t age = (int64_t)now_s - (int64_t)g.ts;
    if (g.data == data_hex && age <= (int64_t)DATAGRAM_COPY_S && age >= -(int64_t)DATAGRAM_COPY_S) return true;
  }
  return false;
}

void WebIncoming::noteDatagram(const std::string& cid, const std::string& data_hex, uint32_t ts_s) {
  std::deque<Datagram>& q = _dgrams[cid];
  Datagram g;
  g.ts = ts_s;
  g.data = data_hex;
  q.push_back(g);
  while (q.size() > KEEP_PER_CONV) q.pop_front();
}

void WebIncoming::noteOwnDatagram(const std::string& cid, const std::string& data_hex, uint32_t ts_s) {
  noteDatagram(cid, data_hex, ts_s);
}

void WebIncoming::loadHistory(const std::string& text) {
  _keys.clear();
  _dgrams.clear();
  JsonDocument d;
  size_t pos = 0;
  while (pos < text.size()) {
    size_t eol = text.find('\n', pos);
    if (eol == std::string::npos) eol = text.size();
    std::string line = text.substr(pos, eol - pos);
    pos = eol + 1;
    bool inc = line.find("\"d\":\"i\"") != std::string::npos, del = line.find("\"del\"") != std::string::npos;
    bool out = line.find("\"d\":\"o\"") != std::string::npos && line.find("\"dt\":") != std::string::npos;   // a picture of ours
    if (!inc && !del && !out) continue;
    d.clear();
    if (deserializeJson(d, line) != DeserializationError::Ok || !d["c"].is<const char*>()) continue;
    std::string cid = d["c"].as<std::string>();
    if (del && d["del"].as<int>() != 0) { forgetConversation(cid); continue; }
    JsonObject m = d["m"];
    if (m.isNull() || !m["t"].is<const char*>()) continue;
    if (std::string(m["d"] | "") == "o") {   // our own datagram: its copy heard back within 300 s is not a new one
      if ((m["dt"] | 0) == DATA_TYPE_MCO_ADVANCED && m["data"].is<const char*>()) noteDatagram(cid, m["data"].as<std::string>(), m["ts"] | 0u);
      continue;
    }
    if (std::string(m["d"] | "") != "i") continue;
    if ((m["dt"] | 0) == DATA_TYPE_MCO_ADVANCED && m["data"].is<const char*>()) {
      noteDatagram(cid, m["data"].as<std::string>(), m["ts"] | 0u);
      continue;
    }
    note(cid, messageKey(m["ts"] | 0u, std::string(m["from"] | ""), m["t"].as<std::string>()));
  }
}

void WebIncoming::tick() {
  if (!_active || _syncing || !_c.ready()) return;
  uint64_t now = _p.nowMs();
  if (!_want && now < _next_poll) return;
  _want = false;
  _syncing = true;
  bool queued = _p.enqueue(std::string(1, (char)CMD_SYNC_NEXT_MESSAGE), [this](const std::vector<std::string>& r) {
    _syncing = false;
    if (!r.empty() && !r[0].empty() && isMessageCode((uint8_t)r[0][0])) {
      onMessageFrame(r[0]);
      _want = true;   // there may be more
    } else {
      _next_poll = _p.nowMs() + POLL_MS;
    }
  });
  if (!queued) { _syncing = false; _next_poll = now + 2000; }
}

bool WebIncoming::onMessageFrame(const std::string& frame) {
  std::string rec;
  bool has = _p.takePath(frame, rec);
  return file(frame, has ? &rec : NULL);
}

unsigned WebIncoming::importInbox(const std::string& data) {
  size_t i = 0;
  unsigned filed = 0;
  std::string path;
  bool has = false;
  while (i + 2 <= data.size()) {
    size_t len = (uint8_t)data[i] | ((size_t)(uint8_t)data[i + 1] << 8);
    if (!len || i + 2 + len > data.size()) break;
    std::string rec = data.substr(i + 2, len);
    i += 2 + len;
    if ((uint8_t)rec[0] == PUSH_WEB_MSG_PATH) { path = rec; has = true; continue; }
    if (isMessageCode((uint8_t)rec[0]) && file(rec, has ? &path : NULL)) filed++;
    has = false;
  }
  return filed;
}

// Frame layouts (see the companion protocol):
//   7   contact   code, prefix (6), path_len, txt_type, ts (4), [author (4) if txt_type is 2], text
//   16  contact   code, snr x4, 0, 0, then as 7
//   8   channel   code, idx, path_len, txt_type, ts (4), text
//   17  channel   code, snr x4, 0, 0, then as 8
//   27  channel datagram   code, snr x4, 0, 0, idx, path_len, data_type (u16 LE), data_len, data
bool WebIncoming::file(const std::string& frame, const std::string* path_rec) {
  const uint8_t* f = (const uint8_t*)frame.data();
  size_t n = frame.size(), i = 1;
  if (n < 1 || !isMessageCode(f[0])) return false;
  uint8_t code = f[0];
  bool dgram = code == RESP_CODE_CHANNEL_DATA_RECV;
  bool v3 = code == RESP_CODE_CONTACT_MSG_V3 || code == RESP_CODE_CHANNEL_MSG_V3 || dgram;
  bool contact = code == RESP_CODE_CONTACT_MSG || code == RESP_CODE_CONTACT_MSG_V3;
  int snr4 = 0;
  if (v3) {
    if (n < 4) return false;
    snr4 = (int8_t)f[1];
    i = 4;
  }

  std::string cid, from, text, key_hex;
  uint8_t path_len = 0, txt_type = 0;
  uint32_t ts = 0;
  std::string data_hex;
  const WebNodeCache::Contact* sender = NULL;
  if (contact) {
    if (i + 6 + 1 + 1 + 4 > n) return false;
    std::string prefix = hexOf(f + i, 6);
    i += 6;
    path_len = f[i++];
    txt_type = f[i++];
    ts = le32(f + i);
    i += 4;
    if (txt_type == 2) {   // signed message: a post in a room, with its author's key prefix
      if (i + 4 > n) return false;
      std::string author = hexOf(f + i, 4), akey;
      i += 4;
      const WebNodeCache::Contact* ac = _c.contactByPrefix(author, &akey);
      from = ac ? WebNodeCache::cname(*ac, akey) : author;
    }
    text = decodeText(f + i, n - i);
    sender = _c.contactByPrefix(prefix, &key_hex);
    if (sender == NULL) _c.wantRefresh();
    cid = sender ? "c:" + key_hex : "c:" + prefix;
  } else {
    unsigned idx;
    std::string raw;
    if (dgram) {
      if (i + 1 + 1 + 2 + 1 > n) return false;
      idx = f[i++];
      path_len = f[i++];
      unsigned data_type = f[i] | ((unsigned)f[i + 1] << 8);
      i += 2;
      size_t data_len = f[i++];
      if (data_len > n - i) return false;
      if (data_type != DATA_TYPE_MCO_ADVANCED) return false;
      data_hex = hexOf(f + i, data_len);
      ts = (uint32_t)(_p.wallMs() / 1000);
      if (!envelopeName(f + i, data_len, from) || from.empty()) from = "Unknown";
    } else {
      if (i + 1 + 1 + 1 + 4 > n) return false;
      idx = f[i++];
      path_len = f[i++];
      txt_type = f[i++];
      ts = le32(f + i);
      i += 4;
      raw = decodeText(f + i, n - i);
    }
    const WebNodeCache::Channel* ch = _c.channel((int)idx);
    if (ch == NULL || ch->name.empty() || ch->secret.empty()) {
      _p.log("a channel message for an unknown channel (slot " + std::to_string(idx) + ") was dropped");
      return false;
    }
    cid = "ch:" + ch->secret;
    size_t cut = raw.find(": ");   // channel text arrives as "sender: message"
    if (dgram) text.clear();
    else if (cut != std::string::npos && cut > 0) { from = raw.substr(0, cut); text = raw.substr(cut + 2); }
    else text = raw;
  }

  if (dgram) {
    if (isDatagramCopy(cid, data_hex, ts)) return false;   // seen before
    noteDatagram(cid, data_hex, ts);
  } else {
    if (!note(cid, messageKey(ts, from, text))) return false;   // seen before
  }

  bool hops_known = path_len != 0xFF;
  unsigned hops = path_len & 63;
  std::string path_hex;
  unsigned ps = 1;
  // the repeaters the message came through, when the interface noted them for this very frame
  if (hops_known && path_rec != NULL && path_rec->size() >= 2 && (uint8_t)(*path_rec)[0] == PUSH_WEB_MSG_PATH && (uint8_t)(*path_rec)[1] == path_len) {
    size_t size = (size_t)(path_len >> 6) + 1, bytes = hops * size;
    if (path_rec->size() >= 2 + bytes && bytes > 0) {
      path_hex = hexOf((const uint8_t*)path_rec->data() + 2, bytes);
      ps = (unsigned)size;
    }
  }

  // The side record may also say which antenna(s) of a dual-antenna radio heard the packet that carried this message
  // (after the path part, if any): 1 = the Yagi only, 2 = both. Nothing is added for the vertical antenna alone.
  unsigned rx_src = 0;
  int yagi_snr4 = 0, yagi_rssi = 0;
  if (path_rec != NULL) {
    size_t at = 0;
    if (path_rec->size() >= 2 && (uint8_t)(*path_rec)[0] == PUSH_WEB_MSG_PATH) at = 2 + (size_t)(((uint8_t)(*path_rec)[1] >> 6) + 1) * ((uint8_t)(*path_rec)[1] & 63);
    if (path_rec->size() >= at + 5 && (uint8_t)(*path_rec)[at] == PUSH_WEB_MSG_RX) {
      unsigned src = (uint8_t)(*path_rec)[at + 1];
      if (src == 1 || src == 2) {
        rx_src = src;
        if (src == 2 && v3) snr4 = (int8_t)(*path_rec)[at + 2];   // heard by both: "snr" stays the vertical antenna's
        yagi_snr4 = (int8_t)(*path_rec)[at + 3];
        yagi_rssi = (int8_t)(*path_rec)[at + 4];
      }
    }
  }

  JsonDocument d;
  d["c"] = cid;
  JsonObject m = d["m"].to<JsonObject>();
  m["id"] = _p.newId();
  m["d"] = "i";
  m["t"] = text;
  m["ts"] = ts;
  if (v3) m["snr"] = snr4 / 4.0; else m["snr"] = nullptr;
  if (rx_src) { m["rx"] = rx_src == 1 ? "y" : "b"; m["ysnr"] = yagi_snr4 / 4.0; m["yrssi"] = yagi_rssi; }
  if (hops_known) m["hops"] = hops; else m["hops"] = nullptr;
  if (!from.empty()) m["from"] = from;
  if (dgram) { m["dt"] = DATA_TYPE_MCO_ADVANCED; m["data"] = data_hex; }
  if (contact && txt_type == 1) m["cli"] = 1;   // the reply to a command we sent
  if (!path_hex.empty()) { m["path"] = path_hex; m["ps"] = ps; }
  std::string line;
  serializeJson(d, line);
  _p.history(line);

  if (contact && txt_type == 0 && sender != NULL && hops_known) learnRoute(key_hex, (int)hops, path_hex, (int)ps);
  return true;
}

// A message that arrived as a flood shows the repeaters it came through. When the node has no route
// to that contact, the same repeaters in reverse are stored as the route to it. Without this every
// message to the contact is a flood, and so is its acknowledgement, which is what gets lost most
// often. If the route turns out not to work, the unacknowledged-message fallback removes it again.
void WebIncoming::learnRoute(const std::string& key_hex, int hops, const std::string& path_hex, int ps) {
  if (_learning.count(key_hex)) return;
  std::vector<std::string> tags;   // already in reverse
  if (hops > 0) {
    if (path_hex.size() != (size_t)hops * ps * 2) return;   // the repeaters were not recorded for this one
    for (size_t at = 0; at < path_hex.size(); at += (size_t)ps * 2) tags.insert(tags.begin(), path_hex.substr(at, (size_t)ps * 2));
  }
  size_t count = tags.size();
  if (count > 63 || count * ps > 64) return;
  uint8_t key[32];
  if (!bytesOfHex(key_hex, key, 32)) return;
  _learning.insert(key_hex);
  std::string ask;
  ask.push_back((char)CMD_GET_CONTACT_BY_KEY);
  ask.append((const char*)key, 32);
  bool queued = _p.enqueue(ask, [this, key_hex, tags, ps, count](const std::vector<std::string>& r) {
    // only a contact the node has no route to
    if (r.empty() || r[0].size() < CONTACT_FRAME - 4 || (uint8_t)r[0][0] != RESP_CODE_CONTACT || (uint8_t)r[0][35] != 0xFF) { _learning.erase(key_hex); return; }
    // CMD_ADD_UPDATE_CONTACT: the contact as the node has it, with only the route changed (its last-modified time dropped)
    std::string frame = r[0].substr(0, CONTACT_FRAME - 4);
    std::string name = WebNodeCache::cname(WebNodeCache::Contact{ cstr((const uint8_t*)frame.data() + 100, 32), 0 }, key_hex);
    frame[0] = (char)CMD_ADD_UPDATE_CONTACT;
    frame[35] = count ? (char)(((ps - 1) << 6) | (int)count) : 0;
    for (size_t k = 36; k < 100; k++) frame[k] = 0;
    for (size_t k = 0; k < count; k++) {
      uint8_t tag[3] = { 0, 0, 0 };
      bytesOfHex(tags[k], tag, (size_t)ps);
      for (int b = 0; b < ps; b++) frame[36 + k * ps + b] = (char)tag[b];
    }
    uint8_t kb[32];
    bytesOfHex(key_hex, kb, 32);
    std::string cid = "c:" + key_hex;
    std::vector<std::string> names;
    for (auto& t : tags) {   // each repeater by name, as the page names the hops of a route
      std::string first;
      size_t found = _c.forwardersByPrefix(t, &first);
      names.push_back(found == 1 ? first + " (" + t + ")" : found > 1 ? t + " (one of " + std::to_string(found) + " known)" : t);
    }
    bool queued2 = _p.enqueue(frame, [this, key_hex, cid, kb2 = std::string((const char*)kb, 32), names, name, count](const std::vector<std::string>& r2) {
      _learning.erase(key_hex);
      if (r2.empty() || r2[0].empty() || (uint8_t)r2[0][0] != RESP_CODE_OK) return;   // for example the contact list is full
      _p.pathChanged((const uint8_t*)kb2.data());
      std::string text;
      if (count) {
        text = "Messages to " + name + " now go through ";
        for (size_t k = 0; k < names.size(); k++) text += (k ? " \xE2\x86\x92 " : "") + names[k];
        text += ", the way this one came in reverse.";
      } else {
        text = "It was heard first-hand, so messages to " + name + " are now sent straight to it.";
      }
      card(cid, "Route learned from this message", text);
    });
    if (!queued2) _learning.erase(key_hex);
  });
  if (!queued) _learning.erase(key_hex);
}

void WebIncoming::card(const std::string& cid, const std::string& title, const std::string& text) {
  JsonDocument d;
  d["c"] = cid;
  JsonObject m = d["m"].to<JsonObject>();
  m["id"] = _p.newId();
  m["d"] = "s";
  m["title"] = title;
  JsonArray rows = m["rows"].to<JsonArray>();
  JsonArray row = rows.add<JsonArray>();
  row.add("");
  row.add(text);
  m["ts"] = (uint32_t)(_p.wallMs() / 1000);
  std::string line;
  serializeJson(d, line);
  _p.history(line);
}

#endif
