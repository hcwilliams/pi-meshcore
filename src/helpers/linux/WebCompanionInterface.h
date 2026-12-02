#pragma once
#include <time.h>

// Companion interface for a browser, on Linux.
//
// A small HTTP server that serves the companion web page (one embedded HTML
// file) and upgrades GET /ws to a WebSocket. Each binary WebSocket message is
// one companion-protocol frame, in either direction, exactly as it would
// travel over BLE; there is no extra framing.
//
// One browser session at a time: a new WebSocket replaces the previous one.
//
// Message history lives on this machine, not in the browser, so it survives
// closing the page and is the same from every device:
//  - web_history.jsonl: the record of conversations, one JSON line per message (or update to
//    one). Only this service writes the file: the page's lines come in through POST /api/history,
//    get a sequence number ("s") and are appended; the page reads it back with GET (the header
//    X-History-Seq says how far it goes). Direct messages the page hands over with POST /api/send
//    are delivered from here (see WebOutbox), with or without a page open, and every step is a
//    history line, also pushed to the page as 0xF2. State of the outbox: web_outbox.json.
//    Settings shared by all devices: web_prefs.json.
//  - Messages sent to the node are the service's business too: channel messages are sent, listened
//    for and sent again from here (WebChannelOutbox), and received messages are fetched from the
//    node (whether or not a page is open), decoded, filed into the history, de-duplicated and used
//    to learn routes (WebIncoming). A page only displays what arrives as history lines (0xF2).
//    web_inbox, the spool of an earlier build, is imported into the history once and removed.
//
// Radio statistics (web_stats.txt) are kept here too, for the page's Metrics view: every packet
// the node receives is counted, whether or not a page is open. For that the interface always
// reports itself connected, so the node keeps telling it what it hears. Packets handed over by
// the node that owns the radio (the co-hosted repeater) were not heard on air: they are counted
// separately and never attributed to a transmitter.
//
// Access control:
//  - If a password is configured, /ws and every /api/ request require ?key=<password>.
//    Note this is plain HTTP: the password and all traffic cross the LAN in
//    clear text. Put a TLS reverse proxy in front if that matters.
//  - A WebSocket upgrade whose Origin does not match the Host header is
//    refused, so another web site open in the same browser cannot drive the
//    node.

#if defined(ARDULINUX_PLATFORM) || defined(LINUX_PLATFORM)

#include "../BaseSerialInterface.h"
#include "WebArbiter.h"
#include "WebChannelOutbox.h"
#include "WebHistory.h"
#include "WebIncoming.h"
#include "WebOutbox.h"
#include <string>
#include <vector>
#include <deque>
#include <map>

// Which antenna(s) heard a received packet (a dual-antenna radio; see DualRadio). src: 0 the vertical (main)
// radio only, 1 the Yagi only, 2 both. Figures are SNR x4 and RSSI; the Yagi's only count when src != 0,
// main's only when src != 1.
struct RxSourceInfo { uint8_t src; int8_t main_snr4, main_rssi, yagi_snr4, yagi_rssi; };

class WebCompanionInterface : public BaseSerialInterface {
  struct Conn {
    int fd;
    bool is_ws;
    bool close_after_flush;
    unsigned long last_active;
    std::string in, out;
    std::string ws_msg;   // payload of a fragmented message being reassembled
    uint32_t session;     // which page session this WebSocket is (0 = not one)
  };

  int _listen_fd;
  bool _enabled;
  bool _radio_connected;
  std::string _data_dir;          // where history and the outbox are kept; empty = keep nothing
  std::string _password;
  std::vector<Conn> _conns;
  // Decides which command the node gets next and whose reply each frame it writes is.
  WebArbiter _arb;
  uint32_t _session;              // the id of the newest page session
  // received message frame -> the path it arrived by, until the frame is filed
  std::deque<std::pair<std::string, std::string> > _paths;

  // ---- direct-message outbox and the single history writer (phase 2)
  class OutPort : public WebOutbox::Port {
  public:
    explicit OutPort(WebCompanionInterface& w) : _w(w) {}
    bool enqueue(const std::string& frame, DoneFn done) override;
    uint64_t nowMs() override;
    uint64_t wallMs() override;
    uint32_t history(const std::string& line) override { return _w.historyLine(line); }
    void pathChanged(const uint8_t key[32]) override;
    int routeTries() override { return _w.routeTries(); }
    void log(const std::string& line) override;
  private:
    WebCompanionInterface& _w;
  };
  // ---- what the service does with the node itself (phase 3): channel messages, received messages
  class NodePort : public WebNodePort {
  public:
    explicit NodePort(WebCompanionInterface& w) : _w(w) {}
    bool enqueue(const std::string& frame, DoneFn done) override;
    uint64_t nowMs() override;
    uint64_t wallMs() override;
    uint32_t history(const std::string& line) override { return _w.historyLine(line); }
    void pathChanged(const uint8_t key[32]) override;
    bool takePath(const std::string& frame, std::string& rec) override { return _w.takePath((const uint8_t*)frame.data(), frame.size(), rec); }
    std::string newId() override;
    void log(const std::string& line) override;
  private:
    WebCompanionInterface& _w;
  };
  class ChanPort : public WebChannelOutbox::Port {
  public:
    explicit ChanPort(WebCompanionInterface& w) : _w(w) {}
    bool enqueue(const std::string& frame, DoneFn done) override;
    uint64_t nowMs() override;
    uint64_t wallMs() override;
    uint32_t history(const std::string& line) override { return _w.historyLine(line); }
    bool selfName(std::string& name) override { return _w._cache.selfName(name); }
    int channelIndex(const std::string& secret_hex) override { return _w._cache.channelIndex(secret_hex); }
    void ownDatagram(const std::string& cid, const std::string& data_hex) override;
    void log(const std::string& line) override;
  private:
    WebCompanionInterface& _w;
  };
  WebHistory _hist;
  OutPort _out_port;
  WebOutbox _outbox;
  NodePort _node_port;
  ChanPort _chan_port;
  WebNodeCache _cache;
  WebIncoming _incoming;
  WebChannelOutbox _chans;
  unsigned long _chans_save_logged;
  int _route_tries_default;       // web_route_tries from the config
  int _route_tries_pref;          // from web_prefs.json, -1 = not set there
  unsigned long _outbox_save_logged;
  uint32_t historyLine(const std::string& line);          // append a line of the service's own; returns its number
  void dropCohostHop(const std::string& key);             // a learned route that begins with the co-hosted repeater loses that hop
  void pushToPage(const std::string& frame);              // a frame the node did not write, for the page that is connected
  void historyStart();
  void prefsLoad();
  int routeTries() const;
  void saveOutbox(unsigned long now);
  void saveChanOutbox(unsigned long now);
  void startIncoming();
  void observePageCommand(const std::string& cmd, const std::vector<std::string>& replies);
  void handleApiPost(Conn& c, const std::string& path, const std::string& body);

  Conn* wsConn();
  const Conn* wsConn() const;
  void acceptNew();
  void readConn(Conn& c);
  void flushConn(Conn& c);
  void closeConn(Conn& c);
  void handleHttp(Conn& c);
  void handleWsData(Conn& c);
  bool keyMatches(const std::string& query) const;
  std::string dataPath(const char* name) const { return _data_dir + "/" + name; }
  void pageStateCheck();
  bool takePath(const uint8_t frame[], size_t len, std::string& rec);

  // what the radio heard, and from whom
  struct Heard { uint32_t n; int32_t snr4_sum, rssi_sum; uint32_t last; };
  bool (*_is_loopback)();
  bool (*_rx_probe)(RxSourceInfo&);         // which antenna(s) heard the packet just received (false: no Yagi radio)
  bool _yagi_configured, _yagi_ok, _yagi_active;   // the radio's state, told to us by main()
  std::string _yagi_error;
  bool _yagi_mode_pref;                     // "Yagi mode", from web_prefs.json: the user's wish, kept on the node
  uint32_t _st_since, _st_air, _st_loop, _st_first_hand, _st_type[16], _st_route[4];
  int64_t _st_snr4_sum, _st_rssi_sum, _st_bytes;
  std::map<std::string, Heard> _st_heard;                         // transmitter -> what was heard from it
  std::map<uint32_t, std::pair<uint32_t, uint32_t> > _st_hours;   // hour since the epoch -> (on air, from the co-hosted node)
  std::string _st_cohost;                                         // public key (hex) of the co-hosted node, once seen
  bool _st_dirty;
  unsigned long _st_saved_at;
  void statsReset();
  void statsNote(const uint8_t frame[], size_t len, bool loopback);
  std::string statsText() const;
  void statsLoad();
  void statsSave(unsigned long now, bool force);

  // The repeaters each node's latest advert came through on its way here (web_advert_routes.txt:
  // one line per node, "key time path-length path"). Recorded as the advert arrives, so the page can
  // show it as a route to that node without searching the packet log.
  struct AdvRoute { uint32_t t; uint8_t path_len; std::string path; };
  std::map<std::string, AdvRoute> _ar;   // public key (hex) -> the route of its latest advert
  bool _ar_dirty;
  unsigned long _ar_saved_at;
  void advRoutesLoad();
  void advRoutesSeed();
  void advRoutesSave(unsigned long now, bool force);
  bool advRouteSet(const std::string& key, uint32_t t, uint8_t path_len, const uint8_t path[]);
  std::string advRoutesJson(const std::string& only) const;

  // Every packet received, kept on disk for the page's packet log (web_packets.bin, with the file
  // before it as web_packets.old, and older ones as web_packets.old2, .old3, ...), so "was it heard?" can be answered after the fact and with no
  // page open. Record: time (4), flags (1: bit 0 = from the co-hosted node), SNR x4 (1), RSSI (1),
  // length (1), then the packet as received.
  std::deque<std::string> _pk_recent;   // the newest records, for a quick first page of the log
  std::string _pk_unsaved;
  unsigned long _pk_saved_at;
  long _pk_file_size;
  void packetNote(const uint8_t frame[], size_t len, bool loopback, const RxSourceInfo* rx);
  void packetsLoad();
  std::string packetsOldPath(int n) const;
  void packetsSave(unsigned long now, bool force);

  // The public node directory (see setDirectory): fetched by a helper process, never in this loop.
  std::string _dir_url, _dir_center;
  int _dir_km;
  int _dir_pid;                    // the helper while it runs, else 0
  unsigned long _dir_next_check;
  time_t _dir_tried_at;
  bool directoryStart();
  void directoryTick(unsigned long now);

  // Observer feedback: every packet this node sends is remembered for a few minutes, and while the
  // page asks, a helper process looks each one up at a public analyzer to see which observers heard it.
  struct OwnTx {
    uint32_t seq;
    double t;                          // when it was first sent, unix seconds
    uint8_t type, route, tag_size;
    int sends;
    std::vector<std::string> tags;     // a direct packet's path, or a trace's hops, as hex
    std::vector<std::string> hashes;   // as the analyzer names it; a trace has one for each hop it has passed
    std::vector<std::string> obs;      // for each hash, the observations as JSON ("" or "[]": none)
    std::string pair;                  // a request: the two tags its reply starts with, as hex; else empty
    std::string rep;                   // the replies seen to it, as JSON ("": none)
    double asked, got;                 // when a lookup last started and last finished, 0: never
    bool pending;
  };
  std::deque<OwnTx> _ob_tx;
  uint32_t _ob_seq;
  std::string _ob_url, _ob_buf, _ob_err;
  int _ob_pid, _ob_fd;
  double _ob_started, _ob_lag_at;
  long _ob_lag;                        // how old the analyzer's newest packet was at _ob_lag_at, -1: unknown
  bool observerStart();
  void observerTick();
  void observerDone();
  std::string observerJson();
  int _pl_pid;                         // the helper that finds each observer's town, while it runs
  time_t _pl_tried_at;
  void placesStart();
  void placesTick();
  void respond(Conn& c, const char* status, const char* content_type, const char* body, size_t body_len, const char* extra_headers = "");

public:
  WebCompanionInterface() : _listen_fd(-1), _enabled(false), _radio_connected(false),
                            _session(0), _out_port(*this), _outbox(_out_port),
                            _node_port(*this), _chan_port(*this), _cache(_node_port), _incoming(_node_port, _cache), _chans(_chan_port),
                            _chans_save_logged(0),
                            _route_tries_default(4), _route_tries_pref(-1), _outbox_save_logged(0),
                            _is_loopback(NULL), _rx_probe(NULL), _yagi_configured(false), _yagi_ok(false), _yagi_active(false), _yagi_mode_pref(false), _st_dirty(false), _st_saved_at(0), _ar_dirty(false), _ar_saved_at(0), _pk_saved_at(0), _pk_file_size(0),
                            _dir_km(700), _dir_pid(0), _dir_next_check(0), _dir_tried_at(0),
                            _ob_seq(0), _ob_pid(0), _ob_fd(-1), _ob_started(0), _ob_lag_at(0), _ob_lag(-1), _pl_pid(0), _pl_tried_at(0) { statsReset(); }

  // Directory for the message history, the offline inbox and the statistics. Without it, nothing is kept.
  void setDataDir(const char* dir) { _data_dir = dir ? dir : ""; statsLoad(); packetsLoad(); advRoutesLoad(); prefsLoad(); historyStart(); }

  // The "route tries" setting used until the page's Settings choose one (web_route_tries): how many
  // unacknowledged tries along a stored route before it is removed. 0, 3, 4 or 5; anything else is 4.
  void setRouteTriesDefault(int tries) { _route_tries_default = (tries == 0 || tries == 3 || tries == 4 || tries == 5) ? tries : 4; }

  // Where the public node directory comes from ("" or "off": never fetch it), how far around the node
  // to keep, and optionally the centre as "lat,lon" when the node's own position is not set.
  void setDirectory(const char* url, int km, const char* center) {
    _dir_url = url ? url : "";
    if (_dir_url == "off" || _dir_url == "none") _dir_url.clear();
    _dir_km = km > 0 ? km : 700;
    _dir_center = center ? center : "";
  }

  // The public analyzers asked which observers heard this node's packets: one address or several,
  // with spaces or commas between them ("" or "off": never asked). Kept with one space between them.
  void setObserver(const char* url) {
    std::string in = url ? url : "", one;
    _ob_url.clear();
    int n = 0;
    for (size_t i = 0; i <= in.size(); i++) {
      char ch = i < in.size() ? in[i] : ' ';
      if (ch != ' ' && ch != ',' && ch != '\t') { one.push_back(ch); continue; }
      while (!one.empty() && one[one.size() - 1] == '/') one.erase(one.size() - 1);
      if (!one.empty() && one != "off" && one != "none" && n < 4) { _ob_url += (n++ ? " " : "") + one; }
      one.clear();
    }
  }
  // A packet this node has just sent, as it went on air.
  void noteOwnTx(const uint8_t raw[], size_t len);
  // the watch on a packet of ours is over: a repeater was heard passing it on (or its target answered), or nobody was
  void noteHop(uint8_t type, uint8_t dest, bool passed, uint8_t sends);
  // An advert has just been accepted: path is the repeaters it came through (path_len as in a packet), none when heard first-hand.
  void noteAdvertPath(const uint8_t pub_key[], uint8_t path_len, const uint8_t path[]);

  // Asked for each received packet: was it handed over by the node that owns the radio, not heard on air?
  void setLoopbackProbe(bool (*fn)()) { _is_loopback = fn; }

  // The optional Yagi radio (see DualRadio). The probe is asked for each received packet; the state is
  // reported to the page by /api/status. yagiMode() is the setting the page changed: the caller hands it to
  // the radio. A mode set while no Yagi radio exists is kept but does nothing (yagi_active stays false).
  void setYagiRxProbe(bool (*fn)(RxSourceInfo&)) { _rx_probe = fn; }
  void setYagiState(bool configured, bool ok, bool active, const char* error) {
    _yagi_configured = configured; _yagi_ok = ok; _yagi_active = active;
    if (error != NULL && _yagi_error != error) _yagi_error = error;
    if (error == NULL && !_yagi_error.empty()) _yagi_error.clear();
  }
  bool yagiMode() const { return _yagi_mode_pref; }

  // Reported to the page by /api/status, so it can say when the node has no radio.
  void setRadioConnected(bool connected) { _radio_connected = connected; }

  // bind_addr: IPv4 address to listen on ("0.0.0.0" for all interfaces).
  // password: NULL or empty for no password.
  bool begin(const char* bind_addr, int port, const char* password);

  // The repeaters a just-queued message frame came through (path_len as in a packet: count and
  // hash size). The service keeps it for the message it files (takePath()); nothing extra goes to the page.
  // rx: NULL, or which antenna(s) of a dual-antenna radio heard the packet that carried the message
  // (RxSourceInfo with src 1 or 2); it travels with the path record and ends up as "rx", "ysnr", "yrssi"
  // in the message's history line. Vertical-only messages (src 0) have nothing to tell.
  void notePath(const uint8_t frame[], size_t len, uint8_t path_len, const uint8_t path[], const RxSourceInfo* rx = NULL);

  // BaseSerialInterface
  void enable() override { _enabled = true; }
  void disable() override { _enabled = false; }
  bool isEnabled() const override { return _enabled; }
  // With somewhere to keep things, the interface is itself a client of the node: see the note on statistics.
  bool isConnected() const override { return wsConn() != NULL || (_enabled && !_data_dir.empty()); }
  void loop() override;
  bool isWriteBusy() const override;
  size_t writeFrame(const uint8_t src[], size_t len) override;
  size_t checkRecvFrame(uint8_t dest[]) override;
};

#endif
