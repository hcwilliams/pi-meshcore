#pragma once
#include <stdint.h>
#include <stddef.h>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <vector>

// Delivery of direct messages for the web companion, so it carries on with no browser open.
//
// The page hands a message over; from then on this class does what the page's sendDirect() used to:
// send it, wait for the delivery confirmation, try again (along the stored route, then flooding),
// and record every step as a history line. It has no sockets and no clock of its own: the caller
// supplies a Port (commands for the node, time, the history, the page), so it can be tested alone.
// Channel messages are handled by WebChannelOutbox, received ones by WebIncoming.
//
// Time: waits run on the monotonic clock, so a step of the system clock cannot make a wait
// negative or instant. Only what is written to disk (web_outbox.json) uses wall-clock
// milliseconds, since the monotonic clock starts again at every process start; when it is read
// back, every wait is clamped to the length it had.
class WebOutbox {
public:
  // What the outbox needs from its surroundings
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
    // The node's stored route to this contact changed: the page should look again
    virtual void pathChanged(const uint8_t key[32]) = 0;
    // "route tries" setting right now: 0, 3, 4 or 5
    virtual int routeTries() = 0;
    virtual void log(const std::string& line) { (void)line; }
  };

  enum St : uint8_t { QUEUED, SENDING, SENT, OK, FAIL };   // QUEUED and SENDING are both "sending" in the history
  enum Status { OUT_OK, OUT_DUP, OUT_BAD, OUT_FULL, OUT_NOT_FOUND, OUT_CONFLICT };

  struct Ack {
    uint32_t code;
    uint64_t wall_ms;   // when the try that issued it was sent (for the file)
    int64_t mono_ms;    // the same on the monotonic clock (for trip times); signed, as a restart may put it before zero
  };

  struct OutMsg {
    std::string id, cid;
    uint8_t key[32];
    std::string text;
    uint32_t ts;
    uint8_t attempt;
    St st;
    int8_t flood;             // -1 no try yet, 0 along the route, 1 flood
    uint8_t on_route, floods;
    bool purged, late, cancelled;
    std::string err;
    uint32_t ack;             // the latest try's code
    std::vector<Ack> acks;    // every code issued
    uint32_t trip;            // ms, 0 = unknown
    uint8_t allowed;          // route-tries setting when the current try started
    uint64_t due_ms;          // SENT: when the wait ends (monotonic)
    uint64_t wait_ms;         // how long that wait is
    int64_t final_ms;         // OK / FAIL: since when (monotonic; signed like mono_ms)
    uint64_t order;           // submission order; a retry goes to the back of the line
    bool slot;                // holds one of the live places, from its first try until OK / FAIL
    uint32_t serial;          // changes with every try, so an answer to an old command is recognised
    OutMsg();
  };

  static const size_t   MAX_ACTIVE      = 50;
  static const size_t   MAX_LIVE        = 4;
  static const size_t   MAX_TEXT        = 150;
  static const unsigned MAX_TRIES       = 16;
  static const size_t   KEEP_CODES      = 60;        // codes remembered for messages that are over
  static const size_t   NODE_ACK_SLOTS  = 8;         // the node's own table of expected acks
  static const uint64_t LATE_WINDOW_MS  = 10 * 60 * 1000;
  static const uint64_t SAVE_EVERY_MS   = 1000;
  static const uint64_t MAX_WAIT_MS     = 10 * 60 * 1000;   // upper bound for a wait read back from the file

  explicit WebOutbox(Port& port);

  // ---- what the page asks for
  Status add(const std::string& id, const std::string& cid, const std::string& text, uint32_t* first_seq);
  // A message of the outbox in the FAIL state, or one the page knows about (cid and text given): start it again
  Status retry(const std::string& id, const std::string& cid, const std::string& text, uint32_t* first_seq);
  Status cancel(const std::string& id);
  // the page forgot a conversation: its messages are dropped without a trace
  void dropConversation(const std::string& cid);
  bool known(const std::string& id) const { return find(id) != NULL; }

  // ---- what the node reports
  void onSendConfirmed(uint32_t code, uint32_t trip_ms);
  // a received packet (as in LOG_RX_DATA, from the radio or the co-hosted node): an ACK in it confirms a message
  void onRxPacket(const uint8_t* raw, size_t len);
  // the node's table also takes codes of messages that did not come from here (an old page sending by itself)
  void noteForeignCode(uint32_t code) { pushRing(code); }

  // ---- the loop
  void tick();

  // ---- the file
  std::string serialize() const;
  bool load(const std::string& json);        // false: not understood (nothing is kept)
  bool takeSave();                           // true at most once a second, when something changed
  void saveFailed() { _dirty = true; }
  bool dirty() const { return _dirty; }

  // After load(): a message the history already shows as over (its line was written, the file was
  // not yet) is over here too, without another line. state: the history's latest state for an id.
  void reconcile(const std::function<bool(const std::string& id, std::string& state)>& state);

  // ---- for the history's start-up check and for diagnostics
  bool inOutbox(const std::string& id) const { return find(id) != NULL; }
  std::string describe() const;              // the GET /api/outbox body
  const std::deque<OutMsg>& items() const { return _items; }
  const std::deque<uint32_t>& ring() const { return _ring; }
  size_t activeCount() const;
  size_t liveCount() const;

private:
  Port& _p;
  std::deque<OutMsg> _items;
  std::deque<uint32_t> _ring;                 // mirror of the node's table of expected acks, oldest first
  std::map<uint32_t, std::string> _codes;     // code -> message id
  std::deque<std::pair<uint32_t, std::string> > _over_codes;   // codes of messages that are over, oldest first
  uint64_t _next_order;
  uint32_t _next_serial;
  bool _busy;                                 // a try is being handed to the node: one at a time, so the ring stays true
  bool _dirty;
  bool _saved_once;
  uint64_t _last_save;

  OutMsg* find(const std::string& id);
  const OutMsg* find(const std::string& id) const;
  void erase(const std::string& id);
  void pushRing(uint32_t code);
  bool ringAllows() const;
  void line(const OutMsg& m);
  std::string lineText(const OutMsg& m) const;
  void startTry(OutMsg& m, uint64_t now);
  void sendText(const std::string& id, uint32_t serial);
  void onSent(const std::string& id, uint32_t serial, const std::vector<std::string>& replies);
  void timedOut(OutMsg& m, uint64_t now);
  void finish(OutMsg& m, St st, uint64_t now);
  void confirm(uint32_t code, uint32_t trip_ms, bool trip_known);
  void resetForRetry(OutMsg& m, uint32_t ts);
  void forgetCodes(const OutMsg& m);
  void trimOverCodes();
  void addCode(OutMsg& m, uint32_t code);
};
