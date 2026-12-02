#pragma once
#include <stdint.h>
#include <stddef.h>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

// Received messages for the web companion, handled by the service itself so that nothing needs a
// browser to be open: they are fetched from the node (SYNC_NEXT_MESSAGE), decoded, filed into the
// history as lines (the page shows what arrives as 0xF2 pushes or reads the history), de-duplicated,
// and a stored route is learned from the way a message came in. Like WebOutbox it has no sockets and
// no clock of its own: the caller supplies a WebNodePort.

// What the service's own logic needs from its surroundings
class WebNodePort {
public:
  virtual ~WebNodePort() {}
  typedef std::function<void(const std::vector<std::string>& replies)> DoneFn;
  // Queue a command for the node; done gets its reply frames (empty: no reply). false: not queued.
  virtual bool enqueue(const std::string& frame, DoneFn done) = 0;
  virtual uint64_t nowMs() = 0;    // monotonic
  virtual uint64_t wallMs() = 0;   // wall clock, milliseconds since 1970
  // Append a history line (given without its sequence number); returns the number it got.
  virtual uint32_t history(const std::string& line) = 0;
  // The node's stored route to this contact changed: the page should look again
  virtual void pathChanged(const uint8_t key[32]) = 0;
  // The record (0xF0, path_len, path bytes) the interface made for this message frame, if any
  virtual bool takePath(const std::string& frame, std::string& rec) = 0;
  virtual std::string newId() = 0;   // 12 lower-case hex digits, random
  virtual void log(const std::string& line) { (void)line; }
};

// What the service knows about the node: its name, its channels and its contacts (name and kind). It
// reads them from the node when it starts and keeps them up to date from what the node announces and
// from the page's commands that change them.
class WebNodeCache {
public:
  struct Contact { std::string name; uint8_t type; };
  struct Channel { std::string name, secret; };   // secret: 32 hex digits

  explicit WebNodeCache(WebNodePort& port);

  void tick();                         // the start-up sequence, its retries, and the refreshes asked for
  bool ready() const { return _state == READY; }

  // the CONTACT and END_OF_CONTACTS frames of the stream this cache asked for
  void onStreamFrame(const std::string& frame);
  // pushes that say a contact changed: ADVERT (0x80), PATH_UPDATED (0x81), NEW_ADVERT (0x8A), CONTACT_DELETED (0x8F)
  void onPush(const uint8_t* frame, size_t len);
  // a command of the page and the node's replies to it (frames that are not pushes)
  void onPageCommand(const std::string& cmd, const std::vector<std::string>& replies);

  bool selfName(std::string& name) const { name = _name; return _have_name; }
  int channelIndex(const std::string& secret_hex) const;
  const Channel* channel(int idx) const;
  size_t channelCount() const { return _channels.size(); }
  // The contact whose key starts with these hex digits (the first, in key order); NULL if none.
  const Contact* contactByPrefix(const std::string& hex_prefix, std::string* key_hex = NULL) const;
  const Contact* contact(const std::string& key_hex) const;
  // the repeaters and room servers whose key starts with these digits
  size_t forwardersByPrefix(const std::string& hex_prefix, std::string* name_of_first) const;
  // a lookup missed: look at the whole list again soon (at most once a minute)
  void wantRefresh();
  size_t contactCount() const { return _contacts.size(); }

  static std::string cname(const Contact& c, const std::string& key_hex) { return c.name.empty() ? key_hex.substr(0, 8) : c.name; }

private:
  enum State : uint8_t { IDLE, DEVQ, APP, CHAN, CONTACTS, READY };
  WebNodePort& _p;
  State _state;
  uint32_t _gen;                       // changes when the sequence starts again, so an answer to an old command is ignored
  uint64_t _retry_at, _begin_at;
  std::string _name;
  bool _have_name;
  unsigned _max_channels;
  std::vector<Channel> _channels;
  std::map<std::string, Contact> _contacts;    // key (hex) -> contact
  std::map<std::string, Contact> _building;
  bool _streaming;
  uint64_t _stream_last;
  bool _want_full, _full_running;
  uint64_t _full_at, _full_next_ok;
  std::deque<std::string> _key_q;
  bool _key_busy;
  std::deque<int> _chan_q;
  bool _chan_busy;

  void begin();
  void failStart(const char* what);
  void readChannel(uint32_t gen, unsigned idx);
  void startStream(uint32_t gen);
  void setChannel(unsigned idx, const std::vector<std::string>& replies);
  static bool parseContact(const uint8_t* f, size_t len, std::string& key_hex, Contact& c);
  void queueKey(const std::string& key_hex);
  void put(const std::string& key_hex, const Contact& c);
  void drop(const std::string& key_hex);
};

class WebIncoming {
public:
  WebIncoming(WebNodePort& port, WebNodeCache& cache);

  static const size_t KEEP_PER_CONV = 300;         // incoming messages remembered per conversation, for duplicates
  static const uint64_t POLL_MS = 30000;           // the safety poll, in case a MSG_WAITING was missed

  // From the history at start-up: what has been filed already (a 'del' line forgets a conversation's)
  void loadHistory(const std::string& text);
  // A channel datagram this node sent (application data, lower-case hex) at ts_s: the same data heard back in that channel
  // within DATAGRAM_COPY_S (300 s, inclusive) counts as a copy and is not filed (it is remembered like a filed one).
  void noteOwnDatagram(const std::string& cid, const std::string& data_hex, uint32_t ts_s);
  void forgetConversation(const std::string& cid) { _keys.erase(cid); _dgrams.erase(cid); }

  // May the sync begin? Called once the cache is ready and the old inbox is dealt with.
  void start() { _active = true; _want = true; }
  bool started() const { return _active; }
  // the node says a message is waiting (MSG_WAITING)
  void wake() { _want = true; }
  void tick();

  // A message frame the node wrote (code 7, 8, 16, 17 or 27): decode it, file it unless it was filed before
  // and learn a route from it. Returns true if it was filed.
  bool onMessageFrame(const std::string& frame);
  // The spool of the earlier build (web_inbox): 2-byte little-endian length, then the frame as a page
  // would have got it; a 0xF0 record belongs to the message after it. Returns how many messages were filed.
  unsigned importInbox(const std::string& data);

  // UTF-8 as a browser's TextDecoder reads it: a leading byte-order mark dropped, each invalid
  // sequence replaced by U+FFFD
  static std::string decodeText(const uint8_t* p, size_t n);

private:
  WebNodePort& _p;
  WebNodeCache& _c;
  bool _active, _want, _syncing;
  uint64_t _next_poll;
  std::map<std::string, std::deque<std::string> > _keys;   // conversation -> keys of the messages filed
  struct Datagram { uint32_t ts; std::string data; };
  std::map<std::string, std::deque<Datagram> > _dgrams;    // conversation -> the channel datagrams filed (time, data as hex)
  std::set<std::string> _learning;                         // contacts a route is being learned for

  bool file(const std::string& frame, const std::string* path_rec);
  bool note(const std::string& cid, const std::string& key);
  bool isDatagramCopy(const std::string& cid, const std::string& data_hex, uint32_t now_s);
  void noteDatagram(const std::string& cid, const std::string& data_hex, uint32_t ts_s);
  void learnRoute(const std::string& key_hex, int hops, const std::string& path_hex, int ps);
  void card(const std::string& cid, const std::string& title, const std::string& text);
};
