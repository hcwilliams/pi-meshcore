#pragma once
#include <stdint.h>
#include <stddef.h>
#include <deque>
#include <functional>
#include <string>
#include <vector>

// Decides which command the node gets next, and whose reply each frame it writes is.
//
// The companion protocol has no request ids: a reply is only known by arriving after its command.
// Two parties send commands here, the page (a browser) and the service itself (the background
// sync, later the outbox), so someone has to keep them apart. This class does, with no sockets and
// no clock of its own (callers pass the time in milliseconds), so it can be tested on its own.
//
// It relies on how the node answers (docs/companion_protocol.md):
//  - The node reads at most one command per loop pass and writes every non-push reply to it before
//    that pass ends. So the frames written between next() handing out a command and the start of
//    the interface's next loop() are that command's replies: the "reply window". closeWindow()
//    ends it.
//  - The only non-push frames written outside a window are the contact stream (CONTACT, then
//    END_OF_CONTACTS) that follows GET_CONTACTS. They have an owner, the party that asked.
//  - APP_START silently kills a running stream, and GET_CONTACTS while one runs is refused, so
//    neither is handed out until the stream has ended.
class WebArbiter {
public:
  enum Owner : uint8_t { OWNER_NONE, OWNER_PAGE, OWNER_SERVICE };

  // What the caller does with a frame the node wrote
  enum Route : uint8_t {
    ROUTE_PUSH,             // a push (code >= 0x80): not a reply; the caller fans it out
    ROUTE_PAGE,             // for the page that is connected now: forward it
    ROUTE_SERVICE,          // a reply to a service command: kept for its done callback
    ROUTE_ORPHAN,           // a reply to a page that has gone: dropped (message frames never get here: WebIncoming files them first)
    ROUTE_STREAM_SERVICE,   // contact stream data for a service that asked for it
    ROUTE_DROP,             // contact stream data nobody wants any more
    ROUTE_UNEXPECTED        // a non-push frame outside any window or stream: logged; forward to the page if there is one
  };

  // replies: the non-push frames of the command's window, in order (empty when it had none)
  typedef std::function<void(const std::vector<std::string>& replies)> DoneFn;
  typedef std::function<void(const std::string& line)> LogFn;
  // told, when a page's command is over, what it was and what the node replied (the page's window)
  typedef std::function<void(const std::string& frame, const std::vector<std::string>& replies)> ObserveFn;

  WebArbiter();

  void setLog(LogFn fn) { _log = fn; }
  void setObserver(ObserveFn fn) { _observe = fn; }

  // A new page session replaces any earlier one (id must not be 0). Commands still queued from
  // the old session are dropped; service commands are kept.
  void pageConnected(uint32_t session);
  // The session ended (a stale id is ignored). Nothing is sent to the node.
  void pageGone(uint32_t session);
  uint32_t pageSession() const { return _page_session; }

  // false when the queue is full (the frame is dropped)
  bool submitPage(uint32_t session, const std::string& frame, unsigned long now);
  bool submitService(const std::string& frame, DoneFn done, unsigned long now);

  // is a service command with this code queued or in the open window?
  bool serviceHas(uint8_t cmd) const;
  void dropServiceQueued(uint8_t cmd);

  // Pick the next command for the node (this is the node's checkRecvFrame) and open its window.
  bool next(std::string& frame, unsigned long now);

  // A frame the node wrote
  Route onFrame(const uint8_t* frame, size_t len, unsigned long now);

  // The node has finished its pass: the window ends, a stream may start, a service command completes.
  void closeWindow();
  bool windowOpen() const { return _win_open; }
  // what the open window is answering: the command and who sent it (OWNER_NONE if no window is open)
  const std::string& windowFrame() const { return _win.frame; }
  Owner windowOwner() const { return _win_open ? _win.owner : OWNER_NONE; }

  // true once if the stream has been silent for too long (it is then ended)
  bool checkStreamWatchdog(unsigned long now);

  bool streamRunning() const { return _stream_running; }
  // the running stream goes to a page that is still there: only then does a slow page slow the node down
  bool pageStreamLive() const;

  size_t pageQueued() const { return _page_q.size(); }
  size_t serviceQueued() const { return _svc_q.size(); }
  unsigned unexpectedCount() const { return _unexpected; }

private:
  struct PendingCmd {
    std::string frame;
    Owner owner;
    uint32_t session;
    unsigned long queued_at;
    DoneFn done;
    PendingCmd() : owner(OWNER_NONE), session(0), queued_at(0) {}
  };

  std::deque<PendingCmd> _page_q, _svc_q;
  bool _win_open;
  PendingCmd _win;
  std::vector<std::string> _win_replies;
  uint32_t _page_session;     // 0 = no page
  bool _stream_running, _stream_discard;
  Owner _stream_owner;
  uint32_t _stream_session;
  unsigned long _stream_last;
  unsigned long _now;         // the latest time given, for what happens in closeWindow()
  bool _last_from_page;
  unsigned _unexpected;
  bool _unexpected_logged;
  unsigned long _unexpected_logged_at;
  LogFn _log;
  ObserveFn _observe;

  bool windowPageLive() const { return _win.owner == OWNER_PAGE && _page_session != 0 && _win.session == _page_session; }
  bool held(const PendingCmd& c) const;
  void say(const std::string& line) { if (_log) _log(line); }
};
