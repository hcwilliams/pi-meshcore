#pragma once
#include <stdint.h>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

// The sequence numbers and the rules for web_history.jsonl, with no file or socket access.
//
// From phase 2 only the service writes the history file. The page still contributes lines, but
// they go through accept(), which numbers them and keeps it from overwriting the delivery state of
// messages the service owns. The caller does the actual reading and writing.
//
// A line looks like {"s":812,"c":"c:..","m":{..}}: "s" counts up by one per line written since
// the history began. A compaction rewrites the file with a first line {"s":N,"c":"","seq":1} so
// the counter survives; the page ignores it (it has no m, fav, rt, sr or del).
class WebHistory {
public:
  WebHistory() : _seq(0) {}

  uint32_t seq() const { return _seq; }

  // Read the whole file at start-up: the highest "s", the ids of service-owned messages and where
  // each of them stands. Lines without an "s" (from before sequence numbers) are fine.
  void scan(const std::string& text);

  // Page lines (one per '\n'-separated line) -> lines to append, numbered. Bad JSON and lines that
  // would overwrite a service-owned message are skipped. 'del' lines are reported through 'deleted'.
  struct Accepted {
    std::string text;                        // lines to append, each ending in '\n'
    unsigned accepted, skipped;
    uint32_t last_seq;                       // number of the last accepted line (0: none)
    std::vector<std::string> deleted;        // conversations the page forgot
    Accepted() : accepted(0), skipped(0), last_seq(0) {}
  };
  Accepted accept(const std::string& body);

  // The page's compaction: the whole new content (same checks, but its own messages are allowed
  // because the page holds their current state, which is what 'base' vouches for). Begins with the
  // marker line that keeps the counter.
  std::string replacement(const std::string& body, unsigned* skipped);

  // A line made by the service (given without "s"): numbered and returned with its newline.
  std::string stamp(const std::string& line, uint32_t* seq = NULL);

  bool owned(const std::string& id) const { return _owned.count(id) != 0; }
  // the state the history last gave an owned message ("sending", "sent", "ok", ...), as read at start-up
  bool latestState(const std::string& id, std::string& st) const;
  void addOwned(const std::string& id) { _owned.insert(id); }

  // Messages of the service that the history leaves in flight ('sending' or 'sent') but that the
  // outbox no longer has: the lines (numbered, with newline) that close them.
  std::string closeOrphans(const std::function<bool(const std::string& id)>& inOutbox, unsigned* closed = NULL);

private:
  struct Track { std::string cid, st; };
  uint32_t _seq;
  std::set<std::string> _owned;
  std::map<std::string, Track> _track;   // owned message -> its latest state, from the scan only

  bool badLine(const std::string& line, bool allow_owned, bool* is_del, std::string* del_cid) const;
  std::string number(const std::string& line);
};
