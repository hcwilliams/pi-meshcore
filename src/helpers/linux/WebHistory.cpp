#include "WebHistory.h"

#if defined(ARDULINUX_PLATFORM) || defined(LINUX_PLATFORM) || defined(MESHCORE_HOST_TEST)

#include <ArduinoJson.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// the next line of a text, without its end of line; false at the end
static bool nextLine(const std::string& text, size_t& pos, std::string& line) {
  if (pos >= text.size()) return false;
  size_t eol = text.find('\n', pos);
  if (eol == std::string::npos) eol = text.size();
  line = text.substr(pos, eol - pos);
  pos = eol + 1;
  while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == ' ' || line[line.size() - 1] == '\t')) line.erase(line.size() - 1);
  size_t a = line.find_first_not_of(" \t");
  if (a != std::string::npos && a > 0) line.erase(0, a);
  return true;
}

// {"s":N, goes in front of what the object already holds
static std::string withSeq(const std::string& line, uint32_t n) {
  char head[32];
  snprintf(head, sizeof(head), "{\"s\":%u", (unsigned)n);
  std::string rest = line.substr(1);
  size_t a = rest.find_first_not_of(" \t");
  if (a != std::string::npos && rest[a] == '}') return std::string(head) + "}";   // an empty object
  return std::string(head) + "," + rest;
}

std::string WebHistory::number(const std::string& line) {
  return withSeq(line, ++_seq);
}

std::string WebHistory::stamp(const std::string& line, uint32_t* seq) {
  JsonDocument d;
  if (deserializeJson(d, line) == DeserializationError::Ok && d["m"]["ob"].is<int>() && d["m"]["id"].is<const char*>()) {
    _owned.insert(d["m"]["id"].as<std::string>());
  }
  std::string out = number(line) + "\n";
  if (seq) *seq = _seq;
  return out;
}

void WebHistory::scan(const std::string& text) {
  size_t pos = 0;
  std::string line;
  JsonDocument d;
  while (nextLine(text, pos, line)) {
    if (line.compare(0, 5, "{\"s\":") == 0) {
      uint32_t s = (uint32_t)strtoul(line.c_str() + 5, NULL, 10);
      if (s > _seq) _seq = s;
    }
    bool ob = line.find("\"ob\"") != std::string::npos, del = line.find("\"del\"") != std::string::npos;
    if (!ob && !del) continue;
    d.clear();
    if (deserializeJson(d, line) != DeserializationError::Ok) continue;
    if (del && d["del"].as<int>() != 0 && d["c"].is<const char*>()) {
      std::string c = d["c"].as<std::string>();
      for (std::map<std::string, Track>::iterator it = _track.begin(); it != _track.end(); ) {
        if (it->second.cid == c) _track.erase(it++); else ++it;
      }
      continue;
    }
    JsonObject m = d["m"];
    if (ob && !m.isNull() && m["id"].is<const char*>() && !m["ob"].isNull()) {
      std::string id = m["id"].as<std::string>();
      _owned.insert(id);
      Track& t = _track[id];
      if (d["c"].is<const char*>()) t.cid = d["c"].as<std::string>();
      if (m["st"].is<const char*>()) t.st = m["st"].as<std::string>();
    }
  }
}

bool WebHistory::latestState(const std::string& id, std::string& st) const {
  std::map<std::string, Track>::const_iterator it = _track.find(id);
  if (it == _track.end() || it->second.st.empty()) return false;
  st = it->second.st;
  return true;
}

// is this page line one to keep out?
bool WebHistory::badLine(const std::string& line, bool allow_owned, bool* is_del, std::string* del_cid) const {
  *is_del = false;
  if (line.empty() || line[0] != '{') return true;
  JsonDocument d;
  if (deserializeJson(d, line) != DeserializationError::Ok || !d.is<JsonObject>()) return true;
  if (!d["s"].isNull()) return true;   // only the service numbers lines
  JsonObject m = d["m"];
  if (!m.isNull() && !allow_owned) {
    // the delivery state of these belongs to the service; the page only reads it
    if (!m["ob"].isNull()) return true;
    if (m["id"].is<const char*>() && _owned.count(m["id"].as<std::string>())) return true;
  }
  if (d["del"].as<int>() != 0 && d["c"].is<const char*>()) {
    *is_del = true;
    *del_cid = d["c"].as<std::string>();
  }
  return false;
}

WebHistory::Accepted WebHistory::accept(const std::string& body) {
  Accepted out;
  size_t pos = 0;
  std::string line;
  while (nextLine(body, pos, line)) {
    if (line.empty()) continue;
    bool del = false;
    std::string cid;
    if (badLine(line, false, &del, &cid)) { out.skipped++; continue; }
    if (del) {
      out.deleted.push_back(cid);
      for (std::map<std::string, Track>::iterator it = _track.begin(); it != _track.end(); ) {
        if (it->second.cid == cid) _track.erase(it++); else ++it;
      }
    }
    out.text += number(line) + "\n";
    out.accepted++;
    out.last_seq = _seq;
  }
  return out;
}

std::string WebHistory::replacement(const std::string& body, unsigned* skipped) {
  char marker[64];
  snprintf(marker, sizeof(marker), "{\"s\":%u,\"c\":\"\",\"seq\":1}\n", (unsigned)_seq);
  std::string out = marker;
  unsigned bad = 0;
  size_t pos = 0;
  std::string line;
  while (nextLine(body, pos, line)) {
    if (line.empty()) continue;
    bool del = false;
    std::string cid;
    if (badLine(line, true, &del, &cid)) { bad++; continue; }
    out += line + "\n";
  }
  if (skipped) *skipped = bad;
  _track.clear();
  scan(out);
  return out;
}

std::string WebHistory::closeOrphans(const std::function<bool(const std::string& id)>& inOutbox, unsigned* closed) {
  std::string out;
  unsigned n = 0;
  for (std::map<std::string, Track>::iterator it = _track.begin(); it != _track.end(); ++it) {
    const std::string& st = it->second.st;
    if ((st != "sending" && st != "sent") || inOutbox(it->first)) continue;
    JsonDocument d;
    d["c"] = it->second.cid;
    JsonObject m = d["m"].to<JsonObject>();
    m["id"] = it->first;
    m["ob"] = 1;
    // a message that never left stays failed; one that went out may well have arrived
    if (st == "sent") { m["st"] = "unknown"; m["err"] = nullptr; }
    else { m["st"] = "fail"; m["err"] = "Not sent: the node restarted"; }
    std::string line;
    serializeJson(d, line);
    out += number(line) + "\n";
    it->second.st = st == "sent" ? "unknown" : "fail";
    n++;
  }
  if (closed) *closed = n;
  return out;
}

#endif
