#pragma once
#include <stdint.h>
#include <stddef.h>
#include <deque>
#include <functional>
#include <string>
#include <vector>

// Channel messages for the web companion, sent and watched from the service so that it carries on
// with no browser open. It does what the page's sendChannel() and chanSee() used to, with one
// difference: every message has its own watch, found by the exact bytes of its packet.
//
// A channel message is a broadcast; nobody confirms it. What this radio can tell is whether a
// repeater passed it on, because it overhears the copy. The service can work out the exact payload of
// the packet the node makes (see expectedPayload), so a copy is recognised by being equal to it. If
// none is overheard within 15 s the message is sent again (the same frame, so the same packet:
// anyone who got the first one ignores the second), up to three sendings.
//
// Like WebOutbox it has no sockets and no clock of its own; the caller supplies a Port.
class WebChannelOutbox {
public:
  class Port {
  public:
    virtual ~Port() {}
    typedef std::function<void(const std::vector<std::string>& replies)> DoneFn;
    // Queue a command for the node; done gets its reply frames (empty: no reply). false: not queued.
    virtual bool enqueue(const std::string& frame, DoneFn done) = 0;
    virtual uint64_t nowMs() = 0;    // monotonic
    virtual uint64_t wallMs() = 0;   // wall clock, milliseconds since 1970
    // Append a history line (given without its sequence number); returns the number it got.
    virtual uint32_t history(const std::string& line) = 0;
    // The node's name as it puts it in front of a channel message; false until it is known
    virtual bool selfName(std::string& name) = 0;
    // The slot that holds this channel (secret as 32 hex digits) with a name; -1 if none does
    virtual int channelIndex(const std::string& secret_hex) = 0;
    // The payload of the packet the node makes for this message (see expectedPayload). Tests give it a
    // stand-in, since the crypto of the native build is a mock.
    virtual std::string groupPayload(const uint8_t secret[16], uint32_t ts, const std::string& name, const std::string& text) {
      return WebChannelOutbox::expectedPayload(secret, ts, name, text);
    }
    // The payload of the packet the node makes for a channel datagram (see expectedDataPayload).
    virtual std::string groupDataPayload(const uint8_t secret[16], uint16_t data_type, const std::string& data) {
      return WebChannelOutbox::expectedDataPayload(secret, data_type, data);
    }
    virtual void ownDatagram(const std::string& cid, const std::string& data_hex) { (void)cid; (void)data_hex; }   // a sending of ours was accepted (OK)
    virtual void log(const std::string& line) { (void)line; }
  };

  enum St : uint8_t { QUEUED, SENDING, LISTEN, DONE, FAIL };   // QUEUED and SENDING are both "sending" in the history; LISTEN and DONE are "chsent"
  enum Status { CH_OK, CH_DUP, CH_BAD, CH_FULL, CH_NOT_FOUND, CH_CONFLICT, CH_NO_CHANNEL };

  struct OutMsg {
    std::string id, cid;
    std::string secret;            // 32 hex digits
    std::string text;
    uint16_t dt;                   // 0: a text; 0x0120: a picture (a channel datagram)
    std::string data;              // a picture's application data, raw bytes
    uint32_t ts;
    St st;
    uint8_t sends;
    std::vector<std::string> relays;   // the repeaters (last hop, hex) heard passing it on
    bool quiet, cancelled;
    std::string err;
    std::string expected;          // the packet payload the current sending makes
    uint64_t due_ms;               // LISTEN: when listening ends (monotonic)
    int64_t final_ms;              // FAIL: since when (monotonic; signed, as a restart may put it before zero)
    uint64_t order;
    bool slot;                     // holds one of the watches, from its first sending until it is over
    uint32_t serial;               // changes with every sending, so an answer to an old command is recognised
    OutMsg();
  };

  static const size_t   MAX_ACTIVE     = 50;
  static const size_t   MAX_WATCHES    = 8;
  static const size_t   MAX_TEXT       = 150;
  static const unsigned MAX_SENDS      = 3;
  static const uint64_t LISTEN_MS      = 15000;
  static const uint64_t FAIL_KEEP_MS   = 10 * 60 * 1000;   // a failed message can be retried by id for this long
  static const uint64_t SAVE_EVERY_MS  = 1000;
  static const size_t   MAX_PACKET_TEXT = 160;             // the node's limit for "name: text"
  static const uint16_t DATA_TYPE_MCO   = 0x0120;          // the only data type it sends
  static const size_t   MAX_DATA        = 165;             // the node's limit for the application data of a channel datagram

  explicit WebChannelOutbox(Port& port);

  // ---- what the page asks for
  Status add(const std::string& id, const std::string& cid, const std::string& text, uint32_t* first_seq);
  // A message of ours in the FAIL state, or one the page knows about (cid and text given): start it again
  Status retry(const std::string& id, const std::string& cid, const std::string& text, uint32_t* first_seq);
  // A picture for a channel: a datagram (data as lower-case hex), which must be an MCO Advanced envelope of an MCOimg v3 body
  Status addData(const std::string& id, const std::string& cid, uint16_t data_type, const std::string& data_hex, uint32_t* first_seq);
  Status retryData(const std::string& id, const std::string& cid, uint16_t data_type, const std::string& data_hex, uint32_t* first_seq);
  Status cancel(const std::string& id);
  void dropConversation(const std::string& cid);
  bool known(const std::string& id) const { return find(id) != NULL; }

  // ---- what the node reports
  // a received packet (as in LOG_RX_DATA): a copy of a message of ours passed on by a repeater. loopback:
  // it came from the co-hosted node, not from the air, which says nothing about the mesh hearing it.
  void onRxPacket(const uint8_t* raw, size_t len, bool loopback);

  // ---- the loop
  void tick();

  // ---- the file
  std::string serialize() const;
  bool load(const std::string& json);
  bool takeSave();
  void saveFailed() { _dirty = true; }
  bool dirty() const { return _dirty; }
  // a message the history already shows as failed is over here too
  void reconcile(const std::function<bool(const std::string& id, std::string& state)>& state);

  std::string describe() const;              // a JSON array, for GET /api/outbox
  const std::deque<OutMsg>& items() const { return _items; }
  size_t activeCount() const;
  size_t watchCount() const;

  // The payload of the group-text packet the node makes for this message: channel hash, MAC, and the
  // encrypted "timestamp, type 0, 'name: text'" (secret: 16 bytes). Public so it can be tested.
  static std::string expectedPayload(const uint8_t secret[16], uint32_t ts, const std::string& name, const std::string& text);

  // The payload of the group-data packet the node makes: channel hash, MAC, and the encrypted
  // "data type (LE), length, data" (secret: 16 bytes; data: raw bytes).
  static std::string expectedDataPayload(const uint8_t secret[16], uint16_t data_type, const std::string& data);

private:
  Port& _p;
  std::deque<OutMsg> _items;
  uint64_t _next_order;
  uint32_t _next_serial;
  bool _dirty, _saved_once;
  uint64_t _last_save;

  OutMsg* find(const std::string& id);
  const OutMsg* find(const std::string& id) const;
  void erase(const std::string& id);
  void line(const OutMsg& m);
  std::string lineText(const OutMsg& m) const;
  void startSend(OutMsg& m);
  void onSent(const std::string& id, uint32_t serial, const std::vector<std::string>& replies);
  void over(OutMsg& m, bool quiet);        // listening is finished: it is "sent", nothing more happens
  void fail(OutMsg& m, const std::string& why);
  static bool validCid(const std::string& cid);
  static bool checkData(uint16_t data_type, const std::string& data_hex, std::string* raw);
  Status restart(OutMsg* m, uint32_t* first_seq);   // a failed message goes out again, as a new submission
};
