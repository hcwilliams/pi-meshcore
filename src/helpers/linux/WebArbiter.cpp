#include "WebArbiter.h"

#include <stdio.h>

// companion protocol codes the arbiter needs to know
static const uint8_t CMD_APP_START             = 1;
static const uint8_t CMD_GET_CONTACTS          = 4;
static const uint8_t RESP_CODE_CONTACTS_START  = 2;
static const uint8_t RESP_CODE_CONTACT         = 3;
static const uint8_t RESP_CODE_END_OF_CONTACTS = 4;
static const uint8_t FIRST_PUSH_CODE           = 0x80;

static const size_t        MAX_PAGE_QUEUE        = 32;
static const size_t        MAX_SERVICE_QUEUE     = 64;
static const unsigned long PAGE_WAIT_MILLIS      = 30000;    // a page command that has waited this long is dropped
static const unsigned long STREAM_IDLE_MILLIS    = 120000;   // a contact stream silent for this long is taken to be over
static const unsigned long UNEXPECTED_LOG_MILLIS = 60000;

static unsigned long since(unsigned long now, unsigned long then) {
  long d = (long)(now - then);   // a little negative when 'then' was read just after 'now'
  return d < 0 ? 0 : (unsigned long)d;
}

WebArbiter::WebArbiter()
    : _win_open(false), _page_session(0), _stream_running(false), _stream_discard(false),
      _stream_owner(OWNER_NONE), _stream_session(0), _stream_last(0), _now(0), _last_from_page(false),
      _unexpected(0), _unexpected_logged(false), _unexpected_logged_at(0) {}

void WebArbiter::pageConnected(uint32_t session) {
  _page_session = session;
  _page_q.clear();   // it held only the old session's commands
  if (_stream_running && !_stream_discard && _stream_owner == OWNER_PAGE && _stream_session != session) {
    _stream_discard = true;   // the node still sends the rest of it; nobody wants it
  }
}

void WebArbiter::pageGone(uint32_t session) {
  if (session == 0 || session != _page_session) return;   // an old session that was already replaced
  _page_session = 0;
  _page_q.clear();
  if (_stream_running && _stream_owner == OWNER_PAGE) _stream_discard = true;
}

bool WebArbiter::submitPage(uint32_t session, const std::string& frame, unsigned long now) {
  if (frame.empty() || session == 0 || session != _page_session) return false;
  if (_page_q.size() >= MAX_PAGE_QUEUE) return false;
  PendingCmd c;
  c.frame = frame;
  c.owner = OWNER_PAGE;
  c.session = session;
  c.queued_at = now;
  _page_q.push_back(c);
  return true;
}

bool WebArbiter::submitService(const std::string& frame, DoneFn done, unsigned long now) {
  if (frame.empty()) return false;
  if (_svc_q.size() >= MAX_SERVICE_QUEUE) {   // a bug in the caller: it should never queue this much
    say("web: service command queue is full, dropping a command");
    return false;
  }
  PendingCmd c;
  c.frame = frame;
  c.owner = OWNER_SERVICE;
  c.queued_at = now;
  c.done = done;
  _svc_q.push_back(c);
  return true;
}

bool WebArbiter::serviceHas(uint8_t cmd) const {
  if (_win_open && _win.owner == OWNER_SERVICE && (uint8_t)_win.frame[0] == cmd) return true;
  for (size_t i = 0; i < _svc_q.size(); i++) {
    if ((uint8_t)_svc_q[i].frame[0] == cmd) return true;
  }
  return false;
}

void WebArbiter::dropServiceQueued(uint8_t cmd) {
  for (size_t i = 0; i < _svc_q.size(); ) {
    if ((uint8_t)_svc_q[i].frame[0] == cmd) _svc_q.erase(_svc_q.begin() + i); else i++;
  }
}

// These two would be answered wrongly while a stream runs: GET_CONTACTS with an error, APP_START by
// silently ending the stream. They wait; the commands behind them in the same queue wait too, so
// each party's commands are still answered in the order it sent them.
bool WebArbiter::held(const PendingCmd& c) const {
  if (!_stream_running) return false;
  uint8_t code = (uint8_t)c.frame[0];
  return code == CMD_GET_CONTACTS || code == CMD_APP_START;
}

bool WebArbiter::next(std::string& frame, unsigned long now) {
  _now = now;
  if (_win_open) closeWindow();   // should not happen: the interface closes it first

  // page commands that waited too long, or that belong to a session that is gone
  while (!_page_q.empty()) {
    const PendingCmd& f = _page_q.front();
    if (f.session != _page_session) {
      _page_q.pop_front();
    } else if (since(now, f.queued_at) > PAGE_WAIT_MILLIS) {
      say("web: dropped a page command that waited too long");
      _page_q.pop_front();
    } else {
      break;
    }
  }

  // alternate between the two queues, so neither can starve the other
  for (int k = 0; k < 2; k++) {
    bool page = (k == 0) ? !_last_from_page : _last_from_page;
    std::deque<PendingCmd>& q = page ? _page_q : _svc_q;
    if (q.empty() || held(q.front())) continue;
    _win = q.front();
    q.pop_front();
    _win_open = true;
    _win_replies.clear();
    _last_from_page = page;
    frame = _win.frame;
    return true;
  }
  return false;
}

bool WebArbiter::pageStreamLive() const {
  return _stream_running && !_stream_discard && _stream_owner == OWNER_PAGE && _page_session != 0 &&
         _stream_session == _page_session;
}

WebArbiter::Route WebArbiter::onFrame(const uint8_t* frame, size_t len, unsigned long now) {
  if (len == 0) return ROUTE_DROP;
  uint8_t code = frame[0];
  if (code >= FIRST_PUSH_CODE) return ROUTE_PUSH;
  _now = now;

  if (_win_open) {   // a reply to the command the node is answering
    _win_replies.push_back(std::string((const char*)frame, len));
    if (_win.owner == OWNER_SERVICE) return ROUTE_SERVICE;
    return windowPageLive() ? ROUTE_PAGE : ROUTE_ORPHAN;
  }

  if (_stream_running && (code == RESP_CODE_CONTACT || code == RESP_CODE_END_OF_CONTACTS)) {
    _stream_last = now;
    Route r;
    if (_stream_discard) r = ROUTE_DROP;
    else if (_stream_owner == OWNER_SERVICE) r = ROUTE_STREAM_SERVICE;
    else r = pageStreamLive() ? ROUTE_PAGE : ROUTE_DROP;
    if (code == RESP_CODE_END_OF_CONTACTS) {
      _stream_running = false;
      _stream_discard = false;
      _stream_owner = OWNER_NONE;
    }
    return r;
  }

  _unexpected++;
  if (!_unexpected_logged || since(now, _unexpected_logged_at) >= UNEXPECTED_LOG_MILLIS) {
    char buf[96];
    snprintf(buf, sizeof(buf), "web: unexpected frame (code %u, %u bytes) outside a reply window", (unsigned)code, (unsigned)len);
    say(buf);
    _unexpected_logged = true;
    _unexpected_logged_at = now;
  }
  return ROUTE_UNEXPECTED;
}

void WebArbiter::closeWindow() {
  if (!_win_open) return;
  PendingCmd w = _win;   // the callback may queue more commands
  std::vector<std::string> replies;
  replies.swap(_win_replies);
  _win_open = false;
  _win = PendingCmd();

  uint8_t cmd = (uint8_t)w.frame[0];
  if (cmd == CMD_GET_CONTACTS && !replies.empty() && (uint8_t)replies[0][0] == RESP_CODE_CONTACTS_START) {
    _stream_running = true;
    _stream_owner = w.owner;
    _stream_session = w.session;
    _stream_last = _now;
    _stream_discard = w.owner == OWNER_PAGE && !(_page_session != 0 && w.session == _page_session);
  } else if (cmd == CMD_APP_START && _stream_running) {
    // cannot happen (it is held while a stream runs), but if it does, the node has dropped the stream
    _stream_running = false;
    _stream_discard = false;
    _stream_owner = OWNER_NONE;
  }
  if (w.owner == OWNER_SERVICE && w.done) w.done(replies);
  else if (w.owner == OWNER_PAGE && _observe) _observe(w.frame, replies);
}

bool WebArbiter::checkStreamWatchdog(unsigned long now) {
  _now = now;
  if (!_stream_running) return false;
  if (since(now, _stream_last) < STREAM_IDLE_MILLIS) return false;
  say("web: a contact stream went silent, treating it as ended");
  _stream_running = false;
  _stream_discard = false;
  _stream_owner = OWNER_NONE;
  return true;
}
