#include "WebCompanionInterface.h"

#if defined(ARDULINUX_PLATFORM) || defined(LINUX_PLATFORM)

#include <ArduinoJson.h>
#include <SHA256.h>
#include <signal.h>
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MAX_CONNS             16
#define MAX_HTTP_HEADER       8192
#define MAX_WS_MESSAGE        4096      // companion frames are at most MAX_FRAME_SIZE
#define HTTP_IDLE_MILLIS      10000
#define WS_WRITE_BUSY_BYTES   16384     // back-pressure for bulk replies (e.g. the contact list)
#define WS_OUT_LIMIT_BYTES    (1024 * 1024)   // a browser that stopped reading gets disconnected
#define MAX_HISTORY_APPEND    (256 * 1024)          // one POST of new history lines
#define MAX_HTTP_BODY         (16 * 1024 * 1024)    // a full history rewrite (compaction)

#define HISTORY_FILE          "web_history.jsonl"
#define OUTBOX_FILE           "web_outbox.json"
#define CHAN_OUTBOX_FILE      "web_chan_outbox.json"   // channel messages in flight (see WebChannelOutbox)
#define PREFS_FILE            "web_prefs.json"        // not prefs.json: that is the node's own
#define MAX_API_BODY          4096                    // /api/send and friends take a few hundred bytes
// Bumped, together with PAGE_REV in the page, whenever what the page and the service say to each
// other changes: an open page that does not match reloads itself.
#define WEB_PAGE_REV          20
#define INBOX_FILE            "web_inbox"             // the spool of the build before the service filed messages itself: imported once
#define STATS_FILE            "web_stats.txt"
#define ADV_ROUTES_FILE       "web_advert_routes.txt"
#define ADV_ROUTES_MAX        4000                 // nodes remembered; the one heard longest ago makes room
#define ADV_ROUTES_SAVE_MILLIS (60 * 1000)
#define DIRECTORY_FILE        "web_directory.json"
#define OBSERVERS_FILE        "web_observers.json"        // the analyzer's observers and the town each is in
#define DIRECTORY_LINKS_FILE  "web_directory_links.txt"   // one line per node: key, a space, its signed advert in hex
#define DIRECTORY_MAX_AGE     (24 * 3600)                 // seconds before the directory is fetched again
#define DIRECTORY_RETRY       (3600)                      // seconds between attempts that failed
#define DIRECTORY_CHECK_MILLIS 60000
#define STATS_SAVE_MILLIS     (5 * 60 * 1000)
#define STATS_KEEP_HOURS      (14 * 24)
#define STATS_MAX_HEARD       2000
#define PACKETS_FILE          "web_packets.bin"
#define PACKETS_OLD_FILE      "web_packets.old"
#define PACKETS_ROTATE_BYTES  (4 * 1024 * 1024)    // per file: a couple of days of a busy mesh
#define PACKETS_KEEP_OLD      31                   // older files kept besides the current one: about 128 MB, a few months
#define PACKETS_RECENT        3000                 // held in memory for the page's first look
#define PACKETS_SAVE_MILLIS   10000

#define PUSH_CODE_PATH_UPDATED        0x81
#define PUSH_CODE_SEND_CONFIRMED      0x82
#define PUSH_CODE_MSG_WAITING         0x83
#define PUSH_CODE_LOG_RX_DATA         0x88
#define PUSH_CODE_WEB_LOG_RX_LOCAL    0xF1   // ours: a LOG_RX_DATA whose packet came from the co-hosted node, not from the air
// ours: a LOG_RX_DATA whose packet the Yagi radio heard (alone or together with the main radio). Layout:
//   0xF5, snr x4, rssi, src (1 = Yagi only, 2 = both), Yagi snr x4, Yagi rssi, the packet as received.
// snr and rssi are the Yagi's when src is 1, and the main (vertical) radio's when src is 2. (0xF3 is the
// hop report, see noteHop(); the first Yagi push shared that code, and the page took every hop report for a packet.)
#define PUSH_CODE_WEB_LOG_RX_SRC      0xF5
#define PUSH_CODE_WEB_MSG_RX          0xF6   // ours, inside a message's side record (see notePath): src, main snr x4, Yagi snr x4, Yagi rssi

// companion protocol codes the background sync needs to know
#define CMD_SYNC_NEXT_MESSAGE         10
#define RESP_CODE_ERR                 1
#define RESP_CODE_CONTACT_MSG_RECV    7
#define RESP_CODE_CHANNEL_MSG_RECV    8
#define RESP_CODE_NO_MORE_MESSAGES    10
#define RESP_CODE_CONTACT_MSG_RECV_V3 16
#define RESP_CODE_CHANNEL_MSG_RECV_V3 17
#define RESP_CODE_CHANNEL_DATA_RECV   27
#define PUSH_CODE_WEB_MSG_PATH        0xF0   // ours, not the node's: the path of the message frame that follows
#define PUSH_CODE_WEB_HISTORY         0xF2   // ours: one history line, as appended
#define CMD_SEND_TXT_MSG              2
#define RESP_CODE_SENT                6
#define MAX_NOTED_PATHS               300    // a little more than the node's message queue

static const char COMPANION_PAGE[] =
#include "companion_page.inc"
;

static bool isMessageFrame(uint8_t code) {
  return code == RESP_CODE_CONTACT_MSG_RECV || code == RESP_CODE_CHANNEL_MSG_RECV
      || code == RESP_CODE_CONTACT_MSG_RECV_V3 || code == RESP_CODE_CHANNEL_MSG_RECV_V3
      || code == RESP_CODE_CHANNEL_DATA_RECV;
}

static uint64_t monoMillis64() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000ULL;
}

static unsigned long nowMillis() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (unsigned long)ts.tv_sec * 1000UL + ts.tv_nsec / 1000000UL;
}

static void wsAppend(std::string& out, const uint8_t src[], size_t len);

// ---------------------------------------------------------------- SHA-1 / base64 (WebSocket handshake only)

static uint32_t rol(uint32_t v, int bits) { return (v << bits) | (v >> (32 - bits)); }

static void sha1(const uint8_t* data, size_t len, uint8_t out[20]) {
  uint32_t h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
  std::string msg((const char*)data, len);
  msg.push_back((char)0x80);
  while (msg.size() % 64 != 56) msg.push_back(0);
  uint64_t bit_len = (uint64_t)len * 8;
  for (int i = 7; i >= 0; i--) msg.push_back((char)(bit_len >> (i * 8)));

  for (size_t off = 0; off < msg.size(); off += 64) {
    uint32_t w[80];
    for (int i = 0; i < 16; i++) {
      const uint8_t* p = (const uint8_t*)&msg[off + i * 4];
      w[i] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
    }
    for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++) {
      uint32_t f, k;
      if (i < 20)      { f = (b & c) | (~b & d);          k = 0x5A827999; }
      else if (i < 40) { f = b ^ c ^ d;                   k = 0x6ED9EBA1; }
      else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
      else             { f = b ^ c ^ d;                   k = 0xCA62C1D6; }
      uint32_t t = rol(a, 5) + f + e + k + w[i];
      e = d; d = c; c = rol(b, 30); b = a; a = t;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
  }
  for (int i = 0; i < 5; i++) {
    out[i * 4] = h[i] >> 24; out[i * 4 + 1] = h[i] >> 16; out[i * 4 + 2] = h[i] >> 8; out[i * 4 + 3] = h[i];
  }
}

static std::string base64(const uint8_t* data, size_t len) {
  static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  for (size_t i = 0; i < len; i += 3) {
    uint32_t v = data[i] << 16;
    if (i + 1 < len) v |= data[i + 1] << 8;
    if (i + 2 < len) v |= data[i + 2];
    out.push_back(tbl[(v >> 18) & 63]);
    out.push_back(tbl[(v >> 12) & 63]);
    out.push_back(i + 1 < len ? tbl[(v >> 6) & 63] : '=');
    out.push_back(i + 2 < len ? tbl[v & 63] : '=');
  }
  return out;
}

// ---------------------------------------------------------------- files

static bool readFile(const std::string& path, std::string& out) {
  out.clear();
  FILE* f = fopen(path.c_str(), "rb");
  if (f == NULL) return errno == ENOENT;   // no file yet is an empty file
  char buf[65536];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
  bool ok = !ferror(f);
  fclose(f);
  return ok;
}

static bool appendFile(const std::string& path, const char* data, size_t len) {
  FILE* f = fopen(path.c_str(), "ab");
  if (f == NULL) return false;
  bool ok = fwrite(data, 1, len, f) == len;
  return (fclose(f) == 0) && ok;
}

// replace a file's contents so that a crash leaves either the old or the new version
static bool writeFileAtomic(const std::string& path, const char* data, size_t len) {
  std::string tmp = path + ".tmp";
  FILE* f = fopen(tmp.c_str(), "wb");
  if (f == NULL) return false;
  bool ok = fwrite(data, 1, len, f) == len;
  ok = (fflush(f) == 0) && ok;
  ok = (fsync(fileno(f)) == 0) && ok;
  ok = (fclose(f) == 0) && ok;
  if (ok) ok = ::rename(tmp.c_str(), path.c_str()) == 0;
  if (!ok) ::unlink(tmp.c_str());
  return ok;
}

static long fileSize(const std::string& path) {
  struct stat st;
  return ::stat(path.c_str(), &st) == 0 ? (long)st.st_size : 0;
}

// ---------------------------------------------------------------- HTTP helpers

static std::string lower(std::string s) {
  for (auto& ch : s) ch = (char)tolower((unsigned char)ch);
  return s;
}

// value of a header (name given in lower case), or "" if absent
static std::string headerValue(const std::string& head, const char* name) {
  size_t pos = 0;
  std::string want = std::string(name) + ":";
  while (true) {
    size_t eol = head.find("\r\n", pos);
    if (eol == std::string::npos || eol == pos) return "";
    std::string line = head.substr(pos, eol - pos);
    if (line.size() > want.size() && lower(line.substr(0, want.size())) == want) {
      size_t start = line.find_first_not_of(" \t", want.size());
      return start == std::string::npos ? "" : line.substr(start);
    }
    pos = eol + 2;
  }
}

static std::string urlDecode(const std::string& s) {
  std::string out;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
      out.push_back((char)strtol(s.substr(i + 1, 2).c_str(), NULL, 16));
      i += 2;
    } else if (s[i] == '+') {
      out.push_back(' ');
    } else {
      out.push_back(s[i]);
    }
  }
  return out;
}

static std::string queryParam(const std::string& query, const char* name) {
  size_t pos = 0;
  std::string want = std::string(name) + "=";
  while (pos < query.size()) {
    size_t amp = query.find('&', pos);
    if (amp == std::string::npos) amp = query.size();
    if (query.compare(pos, want.size(), want) == 0) {
      return urlDecode(query.substr(pos + want.size(), amp - pos - want.size()));
    }
    pos = amp + 1;
  }
  return "";
}

// "http://host:port" -> "host:port"
static std::string originHost(const std::string& origin) {
  size_t p = origin.find("://");
  return p == std::string::npos ? origin : origin.substr(p + 3);
}

// who is on the other end, for the log
static std::string peerName(int fd) {
  struct sockaddr_in a;
  socklen_t n = sizeof(a);
  char ip[INET_ADDRSTRLEN] = "?";
  if (fd >= 0 && ::getpeername(fd, (struct sockaddr*)&a, &n) == 0 && a.sin_family == AF_INET) {
    ::inet_ntop(AF_INET, &a.sin_addr, ip, sizeof(ip));
  }
  return ip;
}

// ---------------------------------------------------------------- node directory

// Run as: python3 -I -c <this> url out_json out_links prefs_json km center
// Streams the public node list (tens of megabytes), keeps the nodes within km of the node, and
// writes two files: a compact list for the page, and each kept node's signed advert for importing.
static const char DIRECTORY_SCRIPT[] = R"PY(
import sys, json, re, math, time, os, codecs, calendar, urllib.request
url, out, links, prefs, km, center = sys.argv[1:7]
km = float(km)
lat = lon = None
m = re.match(r'\s*(-?[\d.]+)\s*,\s*(-?[\d.]+)\s*$', center)
if m:
    lat, lon = float(m.group(1)), float(m.group(2))
else:
    try:
        t = open(prefs, encoding='utf8', errors='replace').read()
        a = re.search(r'\blat"?\s*:\s*(-?[\d.]+)', t); b = re.search(r'\blon"?\s*:\s*(-?[\d.]+)', t)
        if a and b: lat, lon = float(a.group(1)), float(b.group(1))
    except OSError:
        pass
if lat is None or (abs(lat) < 0.0001 and abs(lon) < 0.0001):
    sys.exit('directory: this node has no position, and directory_center is not set')
def dist(a, b):
    p1, p2 = math.radians(lat), math.radians(a)
    h = math.sin((p2 - p1) / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(math.radians(b - lon) / 2) ** 2
    return 12742 * math.asin(math.sqrt(h))
def when(v):
    try: t = calendar.timegm(time.strptime(str(v)[:19], '%Y-%m-%dT%H:%M:%S'))
    except Exception: return 0
    return t if 0 < t <= time.time() + 86400 else 0
keep = {}; total = 0
def consider(n):
    global total
    total += 1
    if not isinstance(n, dict): return
    k = n.get('public_key'); la = n.get('adv_lat'); lo = n.get('adv_lon'); ty = n.get('type')
    if not isinstance(k, str) or not re.fullmatch(r'[0-9a-fA-F]{64}', k) or ty not in (1, 2, 3, 4): return
    if not isinstance(la, (int, float)) or not isinstance(lo, (int, float)) or abs(la) > 90 or abs(lo) > 180: return
    if abs(la) < 0.0001 and abs(lo) < 0.0001: return
    if dist(la, lo) > km: return
    name = n.get('adv_name'); link = n.get('link')
    name = re.sub(r'[\x00-\x1f]', ' ', name)[:48] if isinstance(name, str) else ''
    link = link[11:].lower() if isinstance(link, str) and re.fullmatch(r'meshcore://[0-9a-fA-F]{200,700}', link) else ''
    keep[k.lower()] = ([k.lower(), ty, name, round(la, 5), round(lo, 5), when(n.get('last_advert'))], link)
dec = json.JSONDecoder(); skip = re.compile(r'[\s,\[]*'); inc = codecs.getincrementaldecoder('utf-8')('replace')
req = urllib.request.Request(url, headers={'User-Agent': 'meshcore-web-companion', 'Accept': 'application/json'})
with urllib.request.urlopen(req, timeout=120) as r:
    buf = ''; pos = 0
    while True:
        chunk = r.read(262144)
        buf = buf[pos:] + inc.decode(chunk, not chunk); pos = 0
        while True:
            pos = skip.match(buf, pos).end()
            if pos >= len(buf) or buf[pos] == ']': break
            try: obj, pos = dec.raw_decode(buf, pos)
            except ValueError: break
            consider(obj)
        if not chunk: break
        if len(buf) - pos > 8000000: sys.exit('directory: the reply is not a list of nodes')
if total < 10: sys.exit('directory: the reply held no nodes')
rows = sorted(keep.values(), key=lambda v: v[0][0])
doc = {'ts': int(time.time()), 'src': url, 'center': [round(lat, 3), round(lon, 3)], 'km': km, 'total': total, 'nodes': [v[0] for v in rows]}
for path, text in ((out, json.dumps(doc, separators=(',', ':'), ensure_ascii=False)), (links, ''.join(v[0][0] + ' ' + v[1] + '\n' for v in rows if v[1]))):
    with open(path + '.tmp', 'w', encoding='utf8') as f: f.write(text)
    os.replace(path + '.tmp', path)
sys.stderr.write('directory: kept %d of %d nodes within %d km of %.2f, %.2f\n' % (len(rows), total, km, lat, lon))
)PY";

// Start the helper that fetches the directory. It runs beside the daemon, so the loop never waits for it.
bool WebCompanionInterface::directoryStart() {
  if (_dir_url.empty() || _data_dir.empty() || _dir_pid > 0) return false;
  std::string out = dataPath(DIRECTORY_FILE), links = dataPath(DIRECTORY_LINKS_FILE), prefs = dataPath("prefs.json");
  char km[16];
  snprintf(km, sizeof(km), "%d", _dir_km);
  _dir_tried_at = time(NULL);
  pid_t pid = ::fork();
  if (pid < 0) {
    fprintf(stderr, "web: cannot start the directory helper: %s\n", strerror(errno));
    return false;
  }
  if (pid == 0) {
    for (int fd = 3; fd < 1024; fd++) ::close(fd);   // the radio and the page's sockets are not the helper's business
    if (::nice(10) == -1) { /* best effort */ }
    ::execlp("python3", "python3", "-I", "-c", DIRECTORY_SCRIPT, _dir_url.c_str(), out.c_str(), links.c_str(),
             prefs.c_str(), km, _dir_center.c_str(), (char*)NULL);
    ::_exit(127);
  }
  _dir_pid = (int)pid;
  fprintf(stderr, "web: fetching the node directory from %s\n", _dir_url.c_str());
  return true;
}

void WebCompanionInterface::directoryTick(unsigned long now) {
  if (_dir_pid > 0) {
    int st = 0;
    pid_t r = ::waitpid(_dir_pid, &st, WNOHANG);
    if (r == _dir_pid || (r < 0 && errno != EINTR)) {
      if (r == _dir_pid && !(WIFEXITED(st) && WEXITSTATUS(st) == 0)) {
        fprintf(stderr, "web: the node directory could not be fetched (%s); trying again in an hour\n",
                WIFEXITED(st) && WEXITSTATUS(st) == 127 ? "python3 is not installed" : "see the line above");
      }
      _dir_pid = 0;
    }
    return;
  }
  if (_dir_url.empty() || _data_dir.empty() || now < _dir_next_check) return;
  _dir_next_check = now + DIRECTORY_CHECK_MILLIS;
  time_t t = time(NULL);
  struct stat sb;
  bool have = ::stat(dataPath(DIRECTORY_FILE).c_str(), &sb) == 0;
  if (have && t - sb.st_mtime < DIRECTORY_MAX_AGE) return;
  if (_dir_tried_at != 0 && t - _dir_tried_at < DIRECTORY_RETRY) return;
  directoryStart();
}

// ---------------------------------------------------------------- observer feedback

#define OBSERVER_KEEP      40      // own packets remembered
#define OBSERVER_WINDOW    180.0   // seconds after sending during which a packet is still looked up

// Run as: python3 -I -c <this> "base_url ..." item...   An item is a packet hash, or t:<hash> for one
// of a trace's hashes. Every analyzer named is asked at the same time and their answers are joined.
// Prints "ok <analyzer time> <time of its newest packet>" for the analyzer that is least behind,
// then one line for each hash: the hash, a space, and the observations as a JSON list of
// [observer name, region, observer id, snr, rssi, [path tags], unix time, which analyzer (0: the first)].
static const char OBSERVER_SCRIPT[] = R"PY(
import sys, json, re, time, calendar, signal, threading, email.utils, urllib.request, urllib.error
signal.alarm(30)
bases = [b.rstrip('/') for b in sys.argv[1].split()][:4]; items = sys.argv[2:]
def get(base, path):
    req = urllib.request.Request(base + path, headers={'User-Agent': 'meshcore-web-companion', 'Accept': 'application/json'})
    try:
        with urllib.request.urlopen(req, timeout=8) as r:
            return json.loads(r.read(4000000).decode('utf8', 'replace')), r.headers.get('Date')
    except urllib.error.HTTPError as e:
        if e.code == 404: return None, e.headers.get('Date')
        raise
def when(v):
    try: return calendar.timegm(time.strptime(str(v)[:19], '%Y-%m-%dT%H:%M:%S'))
    except Exception: return 0
def clean(s, n): return re.sub(r'[\x00-\x1f\x7f]', ' ', s)[:n] if isinstance(s, str) else ''
def num(v): return round(v, 1) if isinstance(v, (int, float)) and not isinstance(v, bool) and abs(v) < 1000 else None
def obs(p, src):
    out = []
    seen = p.get('observations')
    for o in (seen if isinstance(seen, list) else [])[:200]:
        if not isinstance(o, dict): continue
        try: path = json.loads(o.get('path_json') or '[]')
        except (ValueError, TypeError): path = []
        path = [x.lower() for x in path if isinstance(x, str) and re.fullmatch(r'[0-9a-fA-F]{2,16}', x)][:64] if isinstance(path, list) else []
        oid = o.get('observer_id')
        out.append([clean(o.get('observer_name'), 40), clean(o.get('observer_iata'), 12), oid.lower() if isinstance(oid, str) and re.fullmatch(r'[0-9a-fA-F]{64}', oid) else '',
                    num(o.get('snr')), num(o.get('rssi')), path, when(o.get('timestamp')), src])
    return out
singles = [x for x in items if x[1:2] != ':']; traces = [x[2:] for x in items if x.startswith('t:')]
asks = sorted((x.split(':')[1:] for x in items if x.startswith('r:')), key=lambda a: -float(a[1]))   # [tags, sent at, hash], newest first
def ask(src, res):   # everything one analyzer knows: res = { ok: (now, newest), obs: { hash: rows }, reps: { request hash: { reply hash: [type, route, seen, rows] } } }
    base = bases[src]
    try:
        d, date = get(base, '/api/packets?limit=1')
        now = calendar.timegm(email.utils.parsedate(date)) if date and email.utils.parsedate(date) else int(time.time())
        rows = d.get('packets') if isinstance(d, dict) else None
        res['ok'] = (now, when(rows[0].get('first_seen')) if rows and isinstance(rows[0], dict) else 0)
        hit = []
        if traces:
            d, _ = get(base, '/api/packets?type=9&limit=30')
            rows = d.get('packets') if isinstance(d, dict) else None
            hit = [p.get('hash') for p in (rows if isinstance(rows, list) else []) if isinstance(p, dict) and p.get('hash') in traces]
        for h in singles + hit:
            d, _ = get(base, '/api/packets/' + h)
            p = d.get('packet') if isinstance(d, dict) else None
            res['obs'][h] = obs(p, src) if isinstance(p, dict) else []
        if asks:   # replies: a packet of type 8 or 1 whose payload starts with the two tags, seen after the request went out
            found = {a[2]: [] for a in asks}
            for ty in (8, 1):
                d, _ = get(base, '/api/packets?type=%d&limit=25' % ty)
                rows = d.get('packets') if isinstance(d, dict) else None
                for p in (rows if isinstance(rows, list) else []):
                    try:
                        raw = bytes.fromhex(p['raw_hex']); rt = raw[0] & 3; at = 1 + (4 if rt in (0, 3) else 0)
                        at += 1 + (raw[at] & 63) * ((raw[at] >> 6) + 1); tags = raw[at:at + 2].hex(); seen = when(p.get('first_seen'))
                        if (raw[0] >> 2) & 15 != ty or not re.fullmatch(r'[0-9a-f]{16}', p.get('hash') or ''): continue
                    except Exception: continue
                    for a in asks:   # the newest request it can answer
                        if a[0] == tags and float(a[1]) - 3 <= seen <= float(a[1]) + 200:
                            if len(found[a[2]]) < 3: found[a[2]].append((ty, rt, seen, p['hash']))
                            break
            for h, reps in found.items():
                for ty, rt, seen, rh in reps:
                    d, _ = get(base, '/api/packets/' + rh)
                    p = d.get('packet') if isinstance(d, dict) else None
                    res['reps'].setdefault(h, {})[rh] = [ty, rt, seen, obs(p, src) if isinstance(p, dict) else []]
    except Exception as e:
        res['err'] = str(e)[:120]
def join(lists):   # one list of reports: an observer that feeds two analyzers is counted once for each copy it heard
    out = []; had = set()
    for rows in lists:
        for r in rows:
            k = (r[2] or r[0], tuple(r[5]))
            if k not in had: had.add(k); out.append(r)
    return out[:300]
got = [{'obs': {}, 'reps': {}} for _ in bases]
ts = [threading.Thread(target=ask, args=(i, got[i]), daemon=True) for i in range(len(bases))]
for t in ts: t.start()
for t in ts: t.join(27)
good = [g for g in got if 'ok' in g]
if not good:
    print('err ' + json.dumps(next((g['err'] for g in got if g.get('err')), 'no analyzer answered')))
else:
    print('ok %d %d' % min((g['ok'] for g in good), key=lambda v: v[0] - v[1] if v[1] else 1e12))
    hashes = list(singles)
    for g in good:
        for h in g['obs']:
            if h not in hashes: hashes.append(h)
    for h in hashes + [h for h in traces if not any(h in g['obs'] for g in good)]:
        print(h + ' ' + json.dumps(join([g['obs'].get(h, []) for g in good]), separators=(',', ':')))
    for a in asks:
        reps = {}
        for g in good:
            for rh, v in g['reps'].get(a[2], {}).items():
                if rh in reps: reps[rh][3] = join([reps[rh][3], v[3]])
                else: reps[rh] = list(v)
        print('rep ' + a[2] + ' ' + json.dumps(sorted(reps.values(), key=lambda v: v[2])[:3], separators=(',', ':')))
sys.stdout.flush()
)PY";

// Run as: python3 -I -c <this> "base_url ..." out_file   Lists the analyzers' observers and finds the town
// and state of each that publishes a position, from OpenStreetMap's reverse geocoder: one request a
// second, the position rounded to about a kilometre, and each answer kept in out_file for next time.
static const char PLACES_SCRIPT[] = R"PY(
import sys, json, re, os, time, signal, urllib.request, urllib.parse
signal.alarm(240)
bases, out = sys.argv[1].split()[:4], sys.argv[2]
def get(url):
    req = urllib.request.Request(url, headers={'User-Agent': 'meshcore-web-companion', 'Accept': 'application/json'})
    with urllib.request.urlopen(req, timeout=15) as r: return json.loads(r.read(4000000).decode('utf8', 'replace'))
def clean(s, n): return re.sub(r'[\x00-\x1f\x7f]', ' ', s)[:n] if isinstance(s, str) else ''
try: was = json.load(open(out, encoding='utf8'))
except Exception: was = {}
old = was.get('obs', {}) if isinstance(was.get('obs'), dict) else {}
if old and was.get('src') == bases and time.time() - (was.get('ts') or 0) < 3 * 24 * 3600: sys.exit(0)   # still fresh, and from these analyzers
rows = []
for base in bases:
    try:
        r = get(base.rstrip('/') + '/api/observers').get('observers')
        rows += r[:400] if isinstance(r, list) else []
    except Exception as e:
        sys.stderr.write('observers: %s did not list its observers: %s\n' % (base, str(e)[:80]))
res = {}; asked = 0
for o in rows:
    if not isinstance(o, dict) or not isinstance(o.get('id'), str) or not re.fullmatch(r'[0-9a-fA-F]{64}', o['id']): continue
    la, lo = o.get('lat'), o.get('lon')
    ok = all(isinstance(v, (int, float)) and not isinstance(v, bool) for v in (la, lo)) and abs(la) <= 90 and abs(lo) <= 180 and (abs(la) > 0.01 or abs(lo) > 0.01)
    row = [clean(o.get('name'), 40), clean(o.get('iata'), 12), round(la, 2) if ok else None, round(lo, 2) if ok else None, '', '']
    if o['id'].lower() in res and res[o['id'].lower()][4]: continue   # listed by an earlier analyzer too
    prev = old.get(o['id'].lower())
    if ok and isinstance(prev, list) and len(prev) == 6 and prev[2:4] == row[2:4] and prev[4]:
        row[4:6] = prev[4:6]
    elif ok and asked < 120:
        if asked: time.sleep(1.1)
        asked += 1
        try:
            a = get('https://nominatim.openstreetmap.org/reverse?' + urllib.parse.urlencode({'format': 'jsonv2', 'zoom': 10, 'addressdetails': 1, 'accept-language': 'en', 'lat': row[2], 'lon': row[3]})).get('address', {})
            st = a.get('ISO3166-2-lvl4', '')
            row[4] = clean(a.get('city') or a.get('town') or a.get('village') or a.get('municipality') or a.get('hamlet') or a.get('county') or '', 40)
            row[5] = clean(st.split('-', 1)[1] if a.get('country_code') == 'us' and '-' in st else a.get('state') or a.get('country') or '', 30)
        except Exception as e:
            sys.stderr.write('observers: no place for %s: %s\n' % (row[0], str(e)[:80]))
    res[o['id'].lower()] = row
if not res: sys.exit('observers: no analyzer listed any')
with open(out + '.tmp', 'w', encoding='utf8') as f: json.dump({'ts': int(time.time()), 'src': bases, 'obs': res}, f, separators=(',', ':'))
os.replace(out + '.tmp', out)
sys.stderr.write('observers: %d listed, %d places looked up\n' % (len(res), asked))
)PY";

void WebCompanionInterface::placesStart() {
  if (_ob_url.empty() || _data_dir.empty() || _pl_pid > 0) return;
  time_t t = time(NULL);
  std::string out = dataPath(OBSERVERS_FILE);
  if (_pl_tried_at != 0 && t - _pl_tried_at < 3600) return;   // the helper leaves at once when the file is fresh and from these analyzers
  _pl_tried_at = t;
  pid_t pid = ::fork();
  if (pid < 0) return;
  if (pid == 0) {
    for (int fd = 3; fd < 1024; fd++) ::close(fd);
    if (::nice(10) == -1) { /* best effort */ }
    ::execlp("python3", "python3", "-I", "-c", PLACES_SCRIPT, _ob_url.c_str(), out.c_str(), (char*)NULL);
    ::_exit(127);
  }
  _pl_pid = (int)pid;
}

void WebCompanionInterface::placesTick() {
  if (_pl_pid <= 0) return;
  int st = 0;
  pid_t r = ::waitpid(_pl_pid, &st, WNOHANG);
  if (r == _pl_pid || (r < 0 && errno != EINTR)) _pl_pid = 0;
}

static double wallNow() {
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}

static std::string hexOf(const uint8_t* p, size_t n);

// Pushed to the page as 0xF3: passed (1) or given up (0), sendings, payload type, first byte of the target's key.
// A page waiting for an answer need not wait the full time for a packet that never got past the first hop.
void WebCompanionInterface::noteHop(uint8_t type, uint8_t dest, bool passed, uint8_t sends) {
  std::string f(1, (char)0xF3);
  f.push_back(passed ? 1 : 0);
  f.push_back((char)sends);
  f.push_back((char)type);
  f.push_back((char)dest);
  pushToPage(f);
}

// ---------------------------------------------------------------- advert routes

static size_t pathBytes(uint8_t path_len) { return (size_t)(path_len & 63) * ((path_len >> 6) + 1); }

bool WebCompanionInterface::advRouteSet(const std::string& key, uint32_t t, uint8_t path_len, const uint8_t path[]) {
  size_t n = pathBytes(path_len);
  if (key.size() != 64 || n > 64) return false;
  AdvRoute& r = _ar[key];
  r.t = t;
  r.path_len = n ? path_len : 0;
  r.path.assign((const char*)path, n);
  if (_ar.size() > ADV_ROUTES_MAX) {
    std::map<std::string, AdvRoute>::iterator oldest = _ar.begin();
    for (std::map<std::string, AdvRoute>::iterator it = _ar.begin(); it != _ar.end(); ++it) if (it->second.t < oldest->second.t) oldest = it;
    _ar.erase(oldest);
  }
  _ar_dirty = true;
  return true;
}

// Pushed to the page as 0xF4: public key (32), time heard (4), path length, path.
void WebCompanionInterface::noteAdvertPath(const uint8_t pub_key[], uint8_t path_len, const uint8_t path[]) {
  if (_is_loopback != NULL && _is_loopback()) return;   // the co-hosted repeater's copy: its path ends at that repeater, not at this radio
  size_t pn = pathBytes(path_len), hs = (size_t)(path_len >> 6) + 1;
  if (pn >= hs && pn <= 64 && _st_cohost.size() == 64 && hexOf(path + pn - hs, hs) == _st_cohost.substr(0, hs * 2)) return;   // the same, told by its last hop
  uint32_t now = (uint32_t)time(NULL);
  if (!advRouteSet(hexOf(pub_key, 32), now, path_len, path)) return;
  std::string f(1, (char)0xF4);
  f.append((const char*)pub_key, 32);
  f.append((const char*)&now, 4);
  size_t n = pathBytes(path_len);
  f.push_back((char)(n ? path_len : 0));
  f.append((const char*)path, n);
  pushToPage(f);
}

static int hexVal(char ch) { return ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1; }

void WebCompanionInterface::advRoutesLoad() {
  _ar.clear();
  _ar_dirty = false;
  if (_data_dir.empty()) return;
  std::string text;
  readFile(dataPath(ADV_ROUTES_FILE), text);
  // The file starts with "#seeded" once the packet log has been read into it. Without that line (no file
  // yet, or one begun before the log was read) the log goes in first and the file's own lines on top.
  bool seeded = text.compare(0, 8, "#seeded\n") == 0;
  if (!seeded) advRoutesSeed();
  size_t i = 0;
  while (i < text.size()) {
    size_t end = text.find('\n', i);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(i, end - i);
    i = end + 1;
    char key[65], hex[130];
    unsigned long t; unsigned int pl;
    hex[0] = 0;
    if (sscanf(line.c_str(), "%64s %lu %u %129s", key, &t, &pl, hex) < 3 || strlen(key) != 64 || pl > 255) continue;
    uint8_t path[64];
    size_t n = pathBytes((uint8_t)pl);
    if (n > 64 || strlen(hex) != n * 2) continue;
    bool good = true;
    for (size_t k = 0; k < n && good; k++) {
      int a = hexVal(hex[k * 2]), b = hexVal(hex[k * 2 + 1]);
      if (a < 0 || b < 0) good = false; else path[k] = (uint8_t)(a * 16 + b);
    }
    if (good) advRouteSet(key, (uint32_t)t, (uint8_t)pl, path);
  }
  _ar_dirty = !seeded && !_ar.empty();
  advRoutesSave(0, true);
}

static size_t packetRecordSize(const char* rec, size_t avail);   // (see packetNote)

// First start with this record: fill it from the packet log, so nodes heard before today have a route too.
// Per node the newest advert (by its own timestamp) counts, and of that advert the first copy heard.
void WebCompanionInterface::advRoutesSeed() {
  std::map<std::string, uint32_t> stamp;
  for (int n = PACKETS_KEEP_OLD; n >= 0; n--) {
    std::string data;
    if (!readFile(n ? packetsOldPath(n) : dataPath(PACKETS_FILE), data)) continue;
    size_t i = 0;
    while (true) {
      size_t total = packetRecordSize(data.data() + i, data.size() - i);
      if (total == 0) break;
      size_t len = (uint8_t)data[i + 7];
      const uint8_t* raw = (const uint8_t*)data.data() + i + 8;
      uint32_t t;
      memcpy(&t, data.data() + i, 4);
      bool loop = (data[i + 4] & 1) != 0;
      i += total;
      if (loop || len < 2 || ((raw[0] >> 2) & 15) != 4) continue;   // adverts heard on air only
      uint8_t route = raw[0] & 3;
      size_t p = 1 + ((route == 0 || route == 3) ? 4 : 0);
      if (p >= len) continue;
      uint8_t pl = raw[p];
      size_t pn = pathBytes(pl);
      if (pn > 64 || p + 1 + pn + 36 > len) continue;
      if (pn && route != 0 && route != 1) continue;   // a routed packet's path is the way ahead, not the way it came
      const uint8_t* pay = raw + p + 1 + pn;
      uint32_t st;
      memcpy(&st, pay + 32, 4);
      std::string key = hexOf(pay, 32);
      std::map<std::string, uint32_t>::iterator have = stamp.find(key);
      if (have != stamp.end() && st <= have->second) continue;
      stamp[key] = st;
      advRouteSet(key, t, pl, raw + p + 1);
    }
  }
}

void WebCompanionInterface::advRoutesSave(unsigned long now, bool force) {
  if (_data_dir.empty() || !_ar_dirty) return;
  if (!force && now - _ar_saved_at < ADV_ROUTES_SAVE_MILLIS) return;
  std::string text = "#seeded\n";
  char num[32];
  for (std::map<std::string, AdvRoute>::const_iterator it = _ar.begin(); it != _ar.end(); ++it) {
    snprintf(num, sizeof(num), " %lu %u ", (unsigned long)it->second.t, (unsigned)it->second.path_len);
    text += it->first + num + hexOf((const uint8_t*)it->second.path.data(), it->second.path.size()) + "\n";
  }
  if (!writeFileAtomic(dataPath(ADV_ROUTES_FILE), text.data(), text.size())) {
    fprintf(stderr, "web: cannot save advert routes to %s: %s\n", dataPath(ADV_ROUTES_FILE).c_str(), strerror(errno));
  }
  _ar_saved_at = now;
  _ar_dirty = false;
}

// {"routes":{"<key>":[time heard, path length, "path in hex"], ...}}; only = one key, or empty for all
std::string WebCompanionInterface::advRoutesJson(const std::string& only) const {
  std::string out = "{\"routes\":{";
  char num[32];
  bool first = true;
  for (std::map<std::string, AdvRoute>::const_iterator it = _ar.begin(); it != _ar.end(); ++it) {
    if (!only.empty() && it->first != only) continue;
    snprintf(num, sizeof(num), "\":[%lu,%u,\"", (unsigned long)it->second.t, (unsigned)it->second.path_len);
    out += (first ? "\"" : ",\"") + it->first + num + hexOf((const uint8_t*)it->second.path.data(), it->second.path.size()) + "\"]";
    first = false;
  }
  return out + "}}\n";
}

void WebCompanionInterface::noteOwnTx(const uint8_t raw[], size_t len) {
  if (_ob_url.empty() || len < 2) return;
  uint8_t route = raw[0] & 3, type = (raw[0] >> 2) & 15;
  size_t at = 1 + ((route == 0 || route == 3) ? 4 : 0);
  if (at >= len) return;
  uint8_t pl = raw[at++];
  OwnTx tx;
  tx.type = type; tx.route = route; tx.sends = 1; tx.asked = tx.got = 0; tx.pending = false;
  tx.t = wallNow();
  if (type == 9) {   // a trace: its path field holds the SNRs gathered so far, and its hops are in the payload
    at += pl;
    if (at + 9 > len) return;
    const uint8_t* pay = raw + at;
    size_t pay_len = len - at, hs = (size_t)1 << (pay[8] & 3), hops = (pay_len - 9) / hs;
    tx.tag_size = (uint8_t)hs;
    for (size_t i = 0; i < hops; i++) tx.tags.push_back(hexOf(pay + 9 + i * hs, hs));
    for (size_t k = 0; k <= hops && k < 64; k++) {   // the analyzer hashes the type, the path length as 16 bits, and the payload
      uint8_t head[3] = { type, (uint8_t)k, 0 }, h[8];
      SHA256 sha;
      sha.update(head, 3);
      sha.update(pay, pay_len);
      sha.finalize(h, 8);
      tx.hashes.push_back(hexOf(h, 8));
    }
  } else {
    size_t hs = (pl >> 6) + 1, cnt = pl & 63;
    if (at + cnt * hs >= len) return;
    tx.tag_size = (uint8_t)hs;
    for (size_t i = 0; i < cnt; i++) tx.tags.push_back(hexOf(raw + at + i * hs, hs));
    at += cnt * hs;
    uint8_t h[8];
    SHA256 sha;
    sha.update(&type, 1);
    sha.update(raw + at, len - at);
    sha.finalize(h, 8);
    tx.hashes.push_back(hexOf(h, 8));
    // a request or a login names its target and then its sender; the reply names them the other way round
    if ((type == 0 || type == 7) && len - at >= 2) { uint8_t pr[2] = { raw[at + 1], raw[at] }; tx.pair = hexOf(pr, 2); }
  }
  for (size_t i = 0; i < _ob_tx.size(); i++) {
    if (_ob_tx[i].hashes[0] == tx.hashes[0]) { _ob_tx[i].sends++; return; }   // the same packet, sent again
  }
  tx.obs.resize(tx.hashes.size());
  tx.seq = ++_ob_seq;
  _ob_tx.push_back(tx);
  if (_ob_tx.size() > OBSERVER_KEEP) _ob_tx.pop_front();
}

// Start a lookup of the packets that are due one. Called when the page asks, so nothing is fetched
// while nobody is looking.
bool WebCompanionInterface::observerStart() {
  if (_ob_url.empty() || _ob_pid > 0) return false;
  double now = wallNow();
  std::vector<std::string> items;
  int singles = 0;
  for (size_t n = _ob_tx.size(); n-- > 0; ) {   // newest first
    OwnTx& tx = _ob_tx[n];
    double age = now - tx.t;
    tx.pending = false;
    if (age > OBSERVER_WINDOW || (tx.asked > 0 && now - tx.asked < (age < 40 ? 5 : 15))) continue;
    if (tx.type != 9 && singles >= 8) continue;
    if (items.size() + tx.hashes.size() > 120) continue;
    if (tx.type != 9) singles++;
    for (size_t i = 0; i < tx.hashes.size(); i++) items.push_back((tx.type == 9 ? "t:" : "") + tx.hashes[i]);
    if (!tx.pair.empty()) { char at[24]; snprintf(at, sizeof(at), ":%.0f:", tx.t); items.push_back("r:" + tx.pair + at + tx.hashes[0]); }
    tx.asked = now;
    tx.pending = true;
  }
  if (items.empty() && _ob_lag_at > 0 && now - _ob_lag_at < 60) return false;
  int fds[2];
  if (::pipe(fds) != 0) return false;
  pid_t pid = ::fork();
  if (pid < 0) {
    ::close(fds[0]); ::close(fds[1]);
    fprintf(stderr, "web: cannot start the observer helper: %s\n", strerror(errno));
    return false;
  }
  if (pid == 0) {
    ::dup2(fds[1], 1);
    for (int fd = 3; fd < 1024; fd++) ::close(fd);
    if (::nice(10) == -1) { /* best effort */ }
    std::vector<char*> argv;
    const char* fixed[] = { "python3", "-I", "-c", OBSERVER_SCRIPT, _ob_url.c_str() };
    for (size_t i = 0; i < 5; i++) argv.push_back((char*)fixed[i]);
    for (size_t i = 0; i < items.size(); i++) argv.push_back((char*)items[i].c_str());
    argv.push_back(NULL);
    ::execvp("python3", argv.data());
    ::_exit(127);
  }
  ::close(fds[1]);
  ::fcntl(fds[0], F_SETFL, ::fcntl(fds[0], F_GETFL, 0) | O_NONBLOCK);
  _ob_fd = fds[0];
  _ob_pid = (int)pid;
  _ob_started = now;
  _ob_buf.clear();
  return true;
}

void WebCompanionInterface::observerTick() {
  if (_ob_pid <= 0) return;
  char buf[4096];
  for (;;) {
    ssize_t n = ::read(_ob_fd, buf, sizeof(buf));
    if (n <= 0) break;
    if (_ob_buf.size() < 2000000) _ob_buf.append(buf, (size_t)n);
  }
  if (wallNow() - _ob_started > 45) ::kill(_ob_pid, SIGKILL);
  int st = 0;
  pid_t r = ::waitpid(_ob_pid, &st, WNOHANG);
  if (r == 0 || (r < 0 && errno == EINTR)) return;
  for (;;) {   // what was still in the pipe when it exited
    ssize_t n = ::read(_ob_fd, buf, sizeof(buf));
    if (n <= 0) break;
    if (_ob_buf.size() < 2000000) _ob_buf.append(buf, (size_t)n);
  }
  ::close(_ob_fd);
  _ob_fd = -1;
  _ob_pid = 0;
  if (r > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0) observerDone();
  else {
    _ob_err = r > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 127 ? "\"python3 is not installed\"" : "\"the lookup did not finish\"";
    for (size_t i = 0; i < _ob_tx.size(); i++) _ob_tx[i].pending = false;
  }
  _ob_buf.clear();
}

void WebCompanionInterface::observerDone() {
  double now = wallNow();
  bool ok = false;
  std::string err = "\"the analyzer gave no answer\"";
  size_t at = 0;
  while (at < _ob_buf.size()) {
    size_t end = _ob_buf.find('\n', at);
    if (end == std::string::npos) end = _ob_buf.size();
    std::string line = _ob_buf.substr(at, end - at);
    at = end + 1;
    if (line.compare(0, 3, "ok ") == 0) {
      long a = 0, b = 0;
      if (sscanf(line.c_str() + 3, "%ld %ld", &a, &b) == 2) {
        ok = true;
        _ob_lag = (a > 0 && b > 0 && a >= b) ? a - b : -1;
        _ob_lag_at = now;
      }
    } else if (line.compare(0, 4, "err ") == 0 && line.size() > 6 && line[4] == '"' && line[line.size() - 1] == '"') {
      err = line.substr(4);
      ok = false;
    } else if (line.size() >= 23 && line.compare(0, 4, "rep ") == 0 && line[20] == ' ' && line[21] == '[' && line[line.size() - 1] == ']') {
      std::string hash = line.substr(4, 16);
      for (size_t i = 0; i < _ob_tx.size(); i++) {
        if (_ob_tx[i].pending && _ob_tx[i].hashes[0] == hash) _ob_tx[i].rep = line.substr(21);
      }
    } else if (line.size() >= 19 && line[16] == ' ' && line[17] == '[' && line[line.size() - 1] == ']') {
      std::string hash = line.substr(0, 16), val = line.substr(17);
      for (size_t i = 0; i < _ob_tx.size(); i++) {
        OwnTx& tx = _ob_tx[i];
        if (!tx.pending) continue;
        for (size_t k = 0; k < tx.hashes.size(); k++) if (tx.hashes[k] == hash) tx.obs[k] = val;
      }
    }
  }
  _ob_err = ok ? "" : err;
  for (size_t i = 0; i < _ob_tx.size(); i++) {
    if (_ob_tx[i].pending && ok) _ob_tx[i].got = now;
    _ob_tx[i].pending = false;
  }
}

std::string WebCompanionInterface::observerJson() {
  double now = wallNow();
  char num[160];
  std::string out = "{\"on\":";
  out += _ob_url.empty() ? "false" : "true";
  out += ",\"busy\":";
  out += _ob_pid > 0 ? "true" : "false";
  snprintf(num, sizeof(num), ",\"lag\":%ld,\"lagAge\":%ld,\"err\":", _ob_lag, _ob_lag_at > 0 ? (long)(now - _ob_lag_at) : -1L);
  out += num;
  out += _ob_err.empty() ? "\"\"" : _ob_err;
  out += ",\"src\":\"";
  for (size_t i = 0; i < _ob_url.size(); i++) { char ch = _ob_url[i]; if (ch >= 0x20 && ch != '"' && ch != '\\' && ch != 0x7f) out.push_back(ch); }
  out += "\",\"tx\":[";   // src: every analyzer asked, with a space between them
  for (size_t i = 0; i < _ob_tx.size(); i++) {
    const OwnTx& tx = _ob_tx[i];
    snprintf(num, sizeof(num), "%s{\"q\":%u,\"t\":%.3f,\"age\":%ld,\"ty\":%d,\"rt\":%d,\"sz\":%d,\"n\":%d,\"got\":%ld,\"tags\":[", i ? "," : "",
             (unsigned)tx.seq, tx.t, (long)((now - tx.t) * 1000), tx.type, tx.route, tx.tag_size, tx.sends, tx.got > 0 ? (long)((tx.got - tx.t) * 1000) : -1L);
    out += num;
    for (size_t k = 0; k < tx.tags.size(); k++) { out += k ? ",\"" : "\""; out += tx.tags[k]; out += "\""; }
    out += "],\"obs\":[";
    bool first = true;
    for (size_t k = 0; k < tx.obs.size(); k++) {
      if (tx.obs[k].size() < 3) continue;
      snprintf(num, sizeof(num), "%s[%d,", first ? "" : ",", (int)k);
      out += num; out += tx.obs[k]; out += "]";
      first = false;
    }
    out += "],\"ask\":";
    out += tx.pair.empty() ? "false" : "true";
    out += ",\"rep\":";
    out += tx.rep.size() > 2 ? tx.rep : "[]";
    out += "}";
  }
  out += "]}\n";
  return out;
}

// ---------------------------------------------------------------- server

bool WebCompanionInterface::begin(const char* bind_addr, int port, const char* password) {
  _password = password ? password : "";

  int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (fd < 0) {
    fprintf(stderr, "web: socket(): %s\n", strerror(errno));
    return false;
  }
  int one = 1;
  ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_port = htons((uint16_t)port);
  if (bind_addr == NULL || *bind_addr == 0) bind_addr = "0.0.0.0";
  if (::inet_pton(AF_INET, bind_addr, &addr.sin_addr) != 1) {
    fprintf(stderr, "web: bad web_bind address '%s'\n", bind_addr);
    ::close(fd);
    return false;
  }
  if (::bind(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0 || ::listen(fd, 8) != 0) {
    fprintf(stderr, "web: cannot listen on %s:%d: %s\n", bind_addr, port, strerror(errno));
    ::close(fd);
    return false;
  }
  _listen_fd = fd;
  _arb.setLog([](const std::string& line) { fprintf(stderr, "%s\n", line.c_str()); });
  // what a page's commands change on the node (its name, channels and contacts) is something the service has to know too
  _arb.setObserver([this](const std::string& cmd, const std::vector<std::string>& replies) { observePageCommand(cmd, replies); });
  return true;
}

WebCompanionInterface::Conn* WebCompanionInterface::wsConn() {
  for (auto& c : _conns) {
    if (c.is_ws && !c.close_after_flush) return &c;
  }
  return NULL;
}

const WebCompanionInterface::Conn* WebCompanionInterface::wsConn() const {
  for (auto& c : _conns) {
    if (c.is_ws && !c.close_after_flush) return &c;
  }
  return NULL;
}

bool WebCompanionInterface::keyMatches(const std::string& query) const {
  if (_password.empty()) return true;
  std::string key = queryParam(query, "key");
  // compare without an early exit, so timing does not reveal how much matched
  unsigned diff = (unsigned)(key.size() ^ _password.size());
  for (size_t i = 0; i < _password.size(); i++) {
    diff |= (unsigned char)_password[i] ^ (unsigned char)(i < key.size() ? key[i] : 0);
  }
  return diff == 0;
}

void WebCompanionInterface::respond(Conn& c, const char* status, const char* content_type, const char* body, size_t body_len, const char* extra_headers) {
  char head[640];
  int n = snprintf(head, sizeof(head),
                   "HTTP/1.1 %s\r\n"
                   "Content-Type: %s\r\n"
                   "Content-Length: %u\r\n"
                   "Cache-Control: no-store\r\n"
                   "X-Content-Type-Options: nosniff\r\n"
                   "X-Frame-Options: DENY\r\n"
                   "Referrer-Policy: no-referrer\r\n"
                   "%s"
                   "Connection: close\r\n\r\n",
                   status, content_type, (unsigned)body_len, extra_headers);
  c.out.append(head, n);
  c.out.append(body, body_len);
  c.close_after_flush = true;
}

void WebCompanionInterface::handleHttp(Conn& c) {
  size_t end = c.in.find("\r\n\r\n");
  if (end == std::string::npos) {
    if (c.in.size() > MAX_HTTP_HEADER) closeConn(c);
    return;
  }
  std::string head = c.in.substr(0, end + 2);

  // request line: METHOD SP target SP version
  size_t eol = head.find("\r\n");
  std::string line = head.substr(0, eol);
  std::string headers = head.substr(eol + 2) + "\r\n";
  size_t sp1 = line.find(' ');
  size_t sp2 = line.find(' ', sp1 + 1);
  if (sp1 == std::string::npos || sp2 == std::string::npos) { closeConn(c); return; }
  std::string method = line.substr(0, sp1);
  std::string target = line.substr(sp1 + 1, sp2 - sp1 - 1);
  std::string path = target, query;
  size_t q = target.find('?');
  if (q != std::string::npos) { path = target.substr(0, q); query = target.substr(q + 1); }

  // a request body (POST) follows the header; wait until all of it has arrived
  size_t body_len = (size_t)strtoul(headerValue(headers, "content-length").c_str(), NULL, 10);
  if (body_len > 0 && (method != "POST" || !keyMatches(query))) {   // don't buffer a body for a stranger
    c.in.clear();
    respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    return;
  }
  if (body_len > MAX_HTTP_BODY) {
    c.in.clear();
    respond(c, "413 Payload Too Large", "text/plain", "too large\n", 10);
    return;
  }
  if (c.in.size() < end + 4 + body_len) return;
  std::string body = c.in.substr(end + 4, body_len);
  c.in.erase(0, end + 4 + body_len);

  if (method == "POST" && path == "/api/directory") {   // fetch the directory now
    if (!keyMatches(query)) {
      respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    } else if (!headerValue(headers, "origin").empty() && lower(originHost(headerValue(headers, "origin"))) != lower(headerValue(headers, "host"))) {
      respond(c, "403 Forbidden", "text/plain", "cross-origin\n", 13);
    } else if (_dir_url.empty() || _data_dir.empty()) {
      respond(c, "200 OK", "text/plain", "off\n", 4);
    } else if (_dir_pid > 0 || directoryStart()) {
      respond(c, "200 OK", "text/plain", "started\n", 8);
    } else {
      respond(c, "500 Internal Server Error", "text/plain", "failed\n", 7);
    }
    return;
  }
  if (method == "POST" && (path == "/api/send" || path == "/api/retry" || path == "/api/cancel" || path == "/api/prefs")) {
    // the same three rules as for the history
    std::string origin = headerValue(headers, "origin");
    if (!origin.empty() && lower(originHost(origin)) != lower(headerValue(headers, "host"))) {
      respond(c, "403 Forbidden", "text/plain", "cross-origin\n", 13);
    } else if (!keyMatches(query)) {
      respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    } else if (_data_dir.empty()) {
      respond(c, "503 Service Unavailable", "text/plain", "no data directory\n", 18);
    } else {
      handleApiPost(c, path, body);
    }
    return;
  }
  if (method == "POST" && (path == "/api/history" || path == "/api/inbox" || path == "/api/stats")) {
    // Same rule as the WebSocket: another web site open in this browser must not be able to write here.
    std::string origin = headerValue(headers, "origin");
    if (!origin.empty() && lower(originHost(origin)) != lower(headerValue(headers, "host"))) {
      respond(c, "403 Forbidden", "text/plain", "cross-origin\n", 13);
    } else if (!keyMatches(query)) {
      respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    } else if (_data_dir.empty()) {
      respond(c, "503 Service Unavailable", "text/plain", "no data directory\n", 18);
    } else if (path == "/api/history" && body.size() > MAX_HISTORY_APPEND && queryParam(query, "replace") != "1") {
      respond(c, "413 Payload Too Large", "text/plain", "too large\n", 10);
    } else {
      bool ok;
      char reply[96];
      int reply_len = 0;
      if (path == "/api/stats") {   // start counting afresh
        statsReset();
        statsSave(nowMillis(), true);
        ok = true;
      } else if (path == "/api/history") {
        // The service is the only writer: lines get a sequence number here, and those that would
        // overwrite the delivery state of a message it owns are dropped.
        if (queryParam(query, "replace") == "1") {
          // a compaction is only valid if nothing was written since the page read the history
          std::string base = queryParam(query, "base");
          if (base.empty() || (uint32_t)strtoul(base.c_str(), NULL, 10) != _hist.seq()) {
            respond(c, "409 Conflict", "text/plain", "history changed\n", 16);
            return;
          }
          unsigned skipped = 0;
          std::string content = _hist.replacement(body, &skipped);
          ok = writeFileAtomic(dataPath(HISTORY_FILE), content.data(), content.size());
          reply_len = snprintf(reply, sizeof(reply), "{\"ok\":true,\"skipped\":%u}\n", skipped);
        } else {
          WebHistory::Accepted a = _hist.accept(body);
          ok = a.text.empty() || appendFile(dataPath(HISTORY_FILE), a.text.data(), a.text.size());
          if (ok) {
            for (auto& cid : a.deleted) {   // the page forgot that conversation
              _outbox.dropConversation(cid);
              _chans.dropConversation(cid);
              _incoming.forgetConversation(cid);
            }
          }
          reply_len = snprintf(reply, sizeof(reply), "{\"ok\":true,\"skipped\":%u,\"s\":%u}\n", a.skipped, (unsigned)a.last_seq);
        }
      } else {
        ok = true;   // /api/inbox: the service files received messages itself now; an old page asking to drop some has nothing to do
      }
      if (ok && reply_len > 0) {
        respond(c, "200 OK", "application/json", reply, reply_len);
      } else if (ok) {
        respond(c, "200 OK", "text/plain", "ok\n", 3);
      } else {
        fprintf(stderr, "web: cannot write %s in %s: %s\n", path.c_str() + 5, _data_dir.c_str(), strerror(errno));
        respond(c, "500 Internal Server Error", "text/plain", "write failed\n", 13);
      }
    }
    return;
  }
  if (method != "GET") {
    respond(c, "405 Method Not Allowed", "text/plain", "not allowed\n", 12);
    return;
  }

  if (path == "/" || path == "/index.html") {
    respond(c, "200 OK", "text/html; charset=utf-8", COMPANION_PAGE, sizeof(COMPANION_PAGE) - 1);
  } else if (path == "/api/auth") {
    // lets the page find out whether a password is needed, and check one
    char body[64];
    bool ok = keyMatches(query);
    std::string why = ok ? queryParam(query, "why") : std::string();
    if (!why.empty()) {   // a page whose start-up failed says why before it retries: keep it in the journal
      if (why.size() > 160) why.resize(160);
      for (auto& ch : why) if ((unsigned char)ch < 0x20 || (unsigned char)ch > 0x7E) ch = '?';
      fprintf(stderr, "web: the page from %s gave up its session: %s\n", peerName(c.fd).c_str(), why.c_str());
    }
    int n = snprintf(body, sizeof(body), "{\"required\":%s,\"ok\":%s}\n", _password.empty() ? "false" : "true", ok ? "true" : "false");
    respond(c, ok ? "200 OK" : "401 Unauthorized", "application/json", body, n);
  } else if (path == "/api/status") {
    if (!keyMatches(query)) {
      respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    } else {
      // yagi_*: the optional second radio on a directional antenna. configured: companion.ini names one; ok: it came
      // up; mode: the user's setting (kept even with no Yagi radio, where it does nothing); active: sends go through
      // it right now (mode on, radio up, the hub's radio settings applied).
      std::string err;
      for (char ch : _yagi_error) { if (ch == '"' || ch == '\\') err.push_back('\\'); err.push_back((unsigned char)ch < 0x20 ? ' ' : ch); }
      std::string body = std::string("{\"radio\":") + (_radio_connected ? "true" : "false") + ",\"rev\":" + std::to_string(WEB_PAGE_REV)
        + ",\"yagi_configured\":" + (_yagi_configured ? "true" : "false") + ",\"yagi_ok\":" + (_yagi_ok ? "true" : "false")
        + ",\"yagi_mode\":" + (_yagi_mode_pref ? "true" : "false") + ",\"yagi_active\":" + (_yagi_active ? "true" : "false")
        + (_yagi_configured && !_yagi_ok && !err.empty() ? ",\"yagi_error\":\"" + err + "\"" : "") + "}\n";
      respond(c, "200 OK", "application/json", body.data(), body.size());
    }
  } else if (path == "/api/stats") {
    if (!keyMatches(query)) {
      respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    } else {
      std::string text = statsText();
      respond(c, "200 OK", "text/plain; charset=utf-8", text.data(), text.size());
    }
  } else if (path == "/api/packets") {
    if (!keyMatches(query)) {
      respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    } else {
      std::string data;
      if (queryParam(query, "all") == "1" && !_data_dir.empty()) {   // everything kept: both files, then what is not yet written
        std::string part;
        // the page asks for the newest two files; files=N reaches further back, oldest first
        int files = atoi(queryParam(query, "files").c_str());
        if (files < 2) files = 2;
        if (files > PACKETS_KEEP_OLD + 1) files = PACKETS_KEEP_OLD + 1;
        packetsSave(nowMillis(), true);
        for (int n = files - 1; n >= 1; n--) {
          if (readFile(packetsOldPath(n), part)) data += part;
        }
        if (readFile(dataPath(PACKETS_FILE), part)) data += part;
      } else {
        for (size_t i = 0; i < _pk_recent.size(); i++) data += _pk_recent[i];
      }
      respond(c, "200 OK", "application/octet-stream", data.data(), data.size());
    }
  } else if (path == "/api/directory") {
    std::string data, want = lower(queryParam(query, "link"));
    if (!keyMatches(query)) {
      respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    } else if (!want.empty()) {   // one node's signed advert, for importing it as a contact
      std::string all, found;
      if (want.size() == 64 && readFile(dataPath(DIRECTORY_LINKS_FILE), all)) {
        size_t at = 0;
        while (at < all.size()) {
          size_t end = all.find('\n', at);
          if (end == std::string::npos) end = all.size();
          if (end - at > 65 && all.compare(at, 64, want) == 0 && all[at + 64] == ' ') { found = all.substr(at + 65, end - at - 65); break; }
          at = end + 1;
        }
      }
      if (found.empty()) respond(c, "404 Not Found", "text/plain", "not in the directory\n", 21);
      else respond(c, "200 OK", "text/plain", found.data(), found.size());
    } else if (!_data_dir.empty() && readFile(dataPath(DIRECTORY_FILE), data) && !data.empty()) {
      respond(c, "200 OK", "application/json; charset=utf-8", data.data(), data.size());
    } else {
      char body[96];
      int n = snprintf(body, sizeof(body), "{\"ts\":0,\"off\":%s,\"busy\":%s,\"nodes\":[]}\n", _dir_url.empty() ? "true" : "false", _dir_pid > 0 ? "true" : "false");
      respond(c, "200 OK", "application/json", body, n);
    }
  } else if (path == "/api/advroutes") {   // the route each node's latest advert took to get here
    if (!keyMatches(query)) {
      respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    } else {
      std::string data = advRoutesJson(lower(queryParam(query, "node")));
      respond(c, "200 OK", "application/json", data.data(), data.size());
    }
  } else if (path == "/api/observers") {   // the analyzer's observers: name, region, rounded position, town, state
    std::string data;
    if (!keyMatches(query)) respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    else if (!_data_dir.empty() && readFile(dataPath(OBSERVERS_FILE), data) && !data.empty()) respond(c, "200 OK", "application/json; charset=utf-8", data.data(), data.size());
    else respond(c, "200 OK", "application/json", "{\"ts\":0,\"obs\":{}}\n", 19);
  } else if (path == "/api/heard") {   // which observers reported this node's own packets
    if (!keyMatches(query)) {
      respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    } else {
      observerStart();
      placesStart();
      std::string data = observerJson();
      respond(c, "200 OK", "application/json; charset=utf-8", data.data(), data.size());
    }
  } else if (path == "/api/inbox") {   // always empty now: an old page finds nothing to file
    if (!keyMatches(query)) respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    else respond(c, "200 OK", "application/octet-stream", "", 0);
  } else if (path == "/api/history") {
    std::string data;
    if (!keyMatches(query)) {
      respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    } else if (!_data_dir.empty() && !readFile(dataPath(HISTORY_FILE), data)) {
      respond(c, "500 Internal Server Error", "text/plain", "read failed\n", 12);
    } else {
      char seq[48];   // how far the history goes, so the page can tell which pushed lines it already has
      snprintf(seq, sizeof(seq), "X-History-Seq: %u\r\n", (unsigned)_hist.seq());
      respond(c, "200 OK", "text/plain; charset=utf-8", data.data(), data.size(), seq);
    }
  } else if (path == "/api/outbox") {   // for tests and diagnostics
    if (!keyMatches(query)) {
      respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    } else {
      std::string body = _outbox.describe();
      body.pop_back();   // its closing brace: the channel messages go in as one more member
      body += ",\"channels\":" + _chans.describe() + "}\n";
      respond(c, "200 OK", "application/json", body.data(), body.size());
    }
  } else if (path == "/api/prefs") {
    if (!keyMatches(query)) {
      respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    } else {
      char body[64];
      int n = snprintf(body, sizeof(body), "{\"route_tries\":%d,\"set\":%s}\n", routeTries(), _route_tries_pref >= 0 ? "true" : "false");
      respond(c, "200 OK", "application/json", body, n);
    }
  } else if (path == "/ws") {
    std::string ws_key = headerValue(headers, "sec-websocket-key");
    std::string origin = headerValue(headers, "origin");
    std::string host = headerValue(headers, "host");
    if (lower(headerValue(headers, "upgrade")) != "websocket" || ws_key.empty()) {
      respond(c, "400 Bad Request", "text/plain", "WebSocket only\n", 15);
    } else if (!origin.empty() && lower(originHost(origin)) != lower(host)) {
      respond(c, "403 Forbidden", "text/plain", "cross-origin\n", 13);
    } else if (!keyMatches(query)) {
      respond(c, "401 Unauthorized", "text/plain", "bad key\n", 8);
    } else {
      // only one session: retire any previous WebSocket (close code 1001 'going away')
      std::string took_from;
      for (auto& other : _conns) {
        if (other.is_ws && &other != &c && !other.close_after_flush) {
          other.out.append("\x88\x02\x03\xE9", 4);
          other.close_after_flush = true;
          took_from = peerName(other.fd);
        }
      }
      fprintf(stderr, "web: page connected from %s%s%s\n", peerName(c.fd).c_str(),
              took_from.empty() ? "" : ", taking over the session of the page from ", took_from.c_str());
      if (atoi(queryParam(query, "rev").c_str()) != WEB_PAGE_REV) {   // pages from before the outbox neither say nor check it
        fprintf(stderr, "web: that page does not give version %d: it is an older one, and needs reloading\n", WEB_PAGE_REV);
      }
      // The new page's commands are answered in turn with the service's own; what the old page had
      // queued is dropped, and a contact stream it left running is drained and thrown away.
      c.session = ++_session;
      _arb.pageConnected(c.session);

      std::string accept_src = ws_key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
      uint8_t digest[20];
      sha1((const uint8_t*)accept_src.data(), accept_src.size(), digest);
      c.out += "HTTP/1.1 101 Switching Protocols\r\n"
               "Upgrade: websocket\r\n"
               "Connection: Upgrade\r\n"
               "Sec-WebSocket-Accept: " + base64(digest, 20) + "\r\n\r\n";
      c.is_ws = true;
    }
  } else if (path == "/favicon.ico") {
    respond(c, "204 No Content", "image/x-icon", "", 0);
  } else {
    respond(c, "404 Not Found", "text/plain", "not found\n", 10);
  }
}

void WebCompanionInterface::handleWsData(Conn& c) {
  while (!c.close_after_flush) {
    if (c.in.size() < 2) return;
    const uint8_t* p = (const uint8_t*)c.in.data();
    bool fin = (p[0] & 0x80) != 0;
    uint8_t opcode = p[0] & 0x0F;
    bool masked = (p[1] & 0x80) != 0;
    uint64_t len = p[1] & 0x7F;
    size_t hdr = 2;
    if (len == 126) {
      if (c.in.size() < 4) return;
      len = ((uint64_t)p[2] << 8) | p[3];
      hdr = 4;
    } else if (len == 127) {
      closeConn(c);   // nothing in this protocol is that large
      return;
    }
    if (!masked || len > MAX_WS_MESSAGE) { closeConn(c); return; }   // browsers always mask
    if (c.in.size() < hdr + 4 + len) return;

    std::string payload(c.in.data() + hdr + 4, (size_t)len);
    const uint8_t* mask = p + hdr;
    for (size_t i = 0; i < payload.size(); i++) payload[i] ^= mask[i % 4];
    c.in.erase(0, hdr + 4 + (size_t)len);

    if (opcode == 0x8) {          // close
      c.out.append("\x88\x00", 2);
      c.close_after_flush = true;
    } else if (opcode == 0x9) {   // ping -> pong
      if (payload.size() <= 125) {
        c.out.push_back((char)0x8A);
        c.out.push_back((char)payload.size());
        c.out += payload;
      }
    } else if (opcode == 0x2 || opcode == 0x0) {   // binary, or a continuation of one
      c.ws_msg += payload;
      if (c.ws_msg.size() > MAX_WS_MESSAGE) { closeConn(c); return; }
      if (fin) {
        if (!c.ws_msg.empty() && c.ws_msg.size() <= MAX_FRAME_SIZE) _arb.submitPage(c.session, c.ws_msg, nowMillis());
        c.ws_msg.clear();
      }
    }
    // text (0x1) and pong (0xA) are ignored
  }
}

void WebCompanionInterface::acceptNew() {
  while (true) {
    int fd = ::accept4(_listen_fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fd < 0) return;
    if (_conns.size() >= MAX_CONNS) { ::close(fd); continue; }
    int one = 1;
    ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    Conn c;
    c.fd = fd;
    c.is_ws = false;
    c.close_after_flush = false;
    c.session = 0;
    c.last_active = nowMillis();
    _conns.push_back(c);
  }
}

void WebCompanionInterface::closeConn(Conn& c) {
  if (c.fd >= 0) {
    // one line per page session in the journal: a page that keeps losing its session to another shows up here
    if (c.is_ws) fprintf(stderr, "web: page from %s disconnected%s\n", peerName(c.fd).c_str(), c.close_after_flush ? " (closed by this node or by the page)" : "");
    if (c.is_ws) _arb.pageGone(c.session);
    ::close(c.fd);
    c.fd = -1;
  }
}

void WebCompanionInterface::readConn(Conn& c) {
  char buf[4096];
  while (c.fd >= 0 && !c.close_after_flush) {
    ssize_t n = ::recv(c.fd, buf, sizeof(buf), 0);
    if (n > 0) {
      c.in.append(buf, n);
      c.last_active = nowMillis();
      if (c.is_ws) handleWsData(c); else handleHttp(c);
      if (c.is_ws && !c.in.empty()) handleWsData(c);   // data that arrived with the upgrade request
    } else if (n == 0) {
      closeConn(c);
    } else {
      if (errno != EAGAIN && errno != EWOULDBLOCK) closeConn(c);
      return;
    }
  }
}

void WebCompanionInterface::flushConn(Conn& c) {
  while (c.fd >= 0 && !c.out.empty()) {
    ssize_t n = ::send(c.fd, c.out.data(), c.out.size(), MSG_NOSIGNAL);
    if (n > 0) {
      c.out.erase(0, n);
      c.last_active = nowMillis();   // a large reply (the history) may take a while to drain
    } else {
      if (errno != EAGAIN && errno != EWOULDBLOCK) closeConn(c);
      break;
    }
  }
  if (c.fd >= 0 && c.out.empty() && c.close_after_flush) closeConn(c);
  if (c.fd >= 0 && c.is_ws && c.out.size() > WS_OUT_LIMIT_BYTES) closeConn(c);
}

// The page that the arbiter answers to may have been closed or retired without closeConn() yet.
void WebCompanionInterface::pageStateCheck() {
  uint32_t s = _arb.pageSession();
  if (s == 0) return;
  const Conn* w = wsConn();
  if (w == NULL || w->session != s) _arb.pageGone(s);
}

void WebCompanionInterface::loop() {
  // The node has had its pass: whatever it wrote since it took a command was that command's reply.
  _arb.closeWindow();
  if (_listen_fd < 0) return;

  acceptNew();
  unsigned long now = nowMillis();
  for (auto& c : _conns) {
    readConn(c);
    flushConn(c);
    // 'now' was read before this connection was served, so last_active can be a millisecond ahead
    // of it: compare as signed, or that wraps to a huge idle time and cuts a large reply short
    if (c.fd >= 0 && !c.is_ws && (long)(now - c.last_active) > (long)HTTP_IDLE_MILLIS) closeConn(c);
  }
  for (size_t i = 0; i < _conns.size(); ) {
    if (_conns[i].fd < 0) _conns.erase(_conns.begin() + i); else i++;
  }
  pageStateCheck();
  _arb.checkStreamWatchdog(now);
  if (_enabled && !_data_dir.empty()) {
    _cache.tick();
    if (_cache.ready() && !_incoming.started()) startIncoming();
    _incoming.tick();
    _outbox.tick();
    _chans.tick();
    saveOutbox(now);
    saveChanOutbox(now);
  }
  directoryTick(now);
  observerTick();
  placesTick();
  statsSave(now, false);
  packetsSave(now, false);
  advRoutesSave(now, false);
}

// ---------------------------------------------------------------- packet log

// Record: time (4), flags, snr x4, rssi, length n, the packet (n bytes), and for flag bit 2 two more bytes.
// flags: bit 0 = not heard on air (from the co-hosted repeater), bit 1 = heard on the Yagi radio,
// bit 2 = heard on BOTH radios (bit 1 is set too). (An older page reads bits 0 and 1 only, and would take the two
// extra bytes for the start of the next record: page revision 18 is the first that writes them.)
// snr and rssi: the Yagi radio's for a packet only it heard (bit 1 alone); the main (vertical) radio's otherwise.
// With bit 2 the two extra bytes after the packet are the Yagi radio's snr x4 and rssi.
static size_t packetRecordSize(const char* rec, size_t avail) {   // 0 when the record is cut short
  if (avail < 8) return 0;
  size_t n = 8 + (uint8_t)rec[7] + ((rec[4] & 4) ? 2 : 0);
  return n <= avail ? n : 0;
}

void WebCompanionInterface::packetNote(const uint8_t frame[], size_t len, bool loopback, const RxSourceInfo* rx) {
  if (len < 4 || len - 3 > 255) return;
  uint32_t now = (uint32_t)time(NULL);
  bool yagi = !loopback && rx != NULL && rx->src != 0, both = yagi && rx->src == 2;
  std::string rec;
  rec.append((const char*)&now, 4);
  rec.push_back((char)((loopback ? 1 : 0) | (yagi ? 2 : 0) | (both ? 4 : 0)));
  rec.push_back((char)(both ? rx->main_snr4 : frame[1]));
  rec.push_back((char)(both ? rx->main_rssi : frame[2]));
  rec.push_back((char)(len - 3));
  rec.append((const char*)frame + 3, len - 3);
  if (both) {
    rec.push_back((char)rx->yagi_snr4);
    rec.push_back((char)rx->yagi_rssi);
  }
  _pk_recent.push_back(rec);
  if (_pk_recent.size() > PACKETS_RECENT) _pk_recent.pop_front();
  if (!_data_dir.empty()) _pk_unsaved += rec;
}

// The file rotated out n rotations ago: web_packets.old, then web_packets.old2, web_packets.old3, ...
std::string WebCompanionInterface::packetsOldPath(int n) const {
  std::string name = PACKETS_OLD_FILE;
  if (n > 1) { char num[12]; snprintf(num, sizeof(num), "%d", n); name += num; }
  return dataPath(name.c_str());
}

void WebCompanionInterface::packetsLoad() {
  if (_data_dir.empty()) return;
  _pk_file_size = fileSize(dataPath(PACKETS_FILE));
  std::string data, older;
  readFile(dataPath(PACKETS_FILE), data);
  // A record cut short by a crash would throw off everything appended after it: cut the file back to its last whole record.
  size_t good = 0, step;
  while ((step = packetRecordSize(data.data() + good, data.size() - good)) != 0) good += step;
  if (good < data.size()) {
    data.resize(good);
    if (::truncate(dataPath(PACKETS_FILE).c_str(), (off_t)good) == 0) _pk_file_size = (long)good;
  }
  if (data.size() < (size_t)PACKETS_RECENT * 60) {   // a young file: the one before it fills the first page out
    readFile(packetsOldPath(1), older);
    data = older + data;
  }
  _pk_recent.clear();
  size_t i = 0;
  while (true) {
    size_t n = packetRecordSize(data.data() + i, data.size() - i);
    if (n == 0) break;   // a torn last record
    _pk_recent.push_back(data.substr(i, n));
    if (_pk_recent.size() > PACKETS_RECENT) _pk_recent.pop_front();
    i += n;
  }
}

void WebCompanionInterface::packetsSave(unsigned long now, bool force) {
  if (_data_dir.empty() || _pk_unsaved.empty()) return;
  if (!force && now - _pk_saved_at < PACKETS_SAVE_MILLIS && _pk_unsaved.size() < 65536) return;
  if (_pk_file_size + (long)_pk_unsaved.size() > PACKETS_ROTATE_BYTES) {
    // every older file moves one place back, and the oldest of all is dropped
    ::unlink(packetsOldPath(PACKETS_KEEP_OLD).c_str());
    for (int n = PACKETS_KEEP_OLD - 1; n >= 1; n--) ::rename(packetsOldPath(n).c_str(), packetsOldPath(n + 1).c_str());
    ::rename(dataPath(PACKETS_FILE).c_str(), packetsOldPath(1).c_str());
    _pk_file_size = 0;
  }
  if (appendFile(dataPath(PACKETS_FILE), _pk_unsaved.data(), _pk_unsaved.size())) {
    _pk_file_size += (long)_pk_unsaved.size();
  } else {
    fprintf(stderr, "web: cannot save the packet log to %s: %s\n", dataPath(PACKETS_FILE).c_str(), strerror(errno));
  }
  _pk_unsaved.clear();
  _pk_saved_at = now;
}

// ---------------------------------------------------------------- statistics

static std::string hexOf(const uint8_t* p, size_t n) {
  static const char digits[] = "0123456789abcdef";
  std::string out;
  for (size_t i = 0; i < n; i++) { out.push_back(digits[p[i] >> 4]); out.push_back(digits[p[i] & 15]); }
  return out;
}

void WebCompanionInterface::statsReset() {
  _st_since = (uint32_t)time(NULL);
  _st_air = _st_loop = _st_first_hand = 0;
  memset(_st_type, 0, sizeof(_st_type));
  memset(_st_route, 0, sizeof(_st_route));
  _st_snr4_sum = _st_rssi_sum = _st_bytes = 0;
  _st_heard.clear();
  _st_hours.clear();
  _st_dirty = true;   // _st_cohost is kept: it is a fact about this machine, not a count
}

// frame: a LOG_RX_DATA push = code, SNR x4, RSSI, then the packet as received
void WebCompanionInterface::statsNote(const uint8_t frame[], size_t len, bool loopback) {
  if (len < 5) return;
  const uint8_t* raw = frame + 3;
  size_t n = len - 3;
  uint32_t now = (uint32_t)time(NULL);
  std::pair<uint32_t, uint32_t>& hour = _st_hours[now / 3600];
  while (_st_hours.size() > STATS_KEEP_HOURS) _st_hours.erase(_st_hours.begin());
  _st_dirty = true;

  // packet layout: header, [4 bytes of transport codes], path length, path, payload
  uint8_t route = raw[0] & 3, type = (raw[0] >> 2) & 15;
  size_t i = 1;
  if (route == 0 || route == 3) i += 4;
  bool parsed = i < n;
  uint8_t hops = 0, hash_size = 1;
  const uint8_t* path = NULL;
  const uint8_t* payload = NULL;
  size_t payload_len = 0;
  if (parsed) {
    hops = raw[i] & 63;
    hash_size = (raw[i] >> 6) + 1;
    i++;
    parsed = i + (size_t)hops * hash_size <= n;
    if (parsed) { path = raw + i; payload = path + (size_t)hops * hash_size; payload_len = n - i - (size_t)hops * hash_size; }
  }
  bool flood = route <= 1;

  if (loopback) {
    // Not heard by the radio. An advert it originated tells us which node the co-hosted one is.
    _st_loop++;
    hour.second++;
    // (its periodic local advert is sent zero-hop on a direct route, its wide one as a flood)
    if (parsed && type == 4 && hops == 0 && payload_len >= 32) {
      std::string key = hexOf(payload, 32);
      if (key != _st_cohost) { _st_cohost = key; _st_saved_at = 0; }   // worth saving straight away
    }
    return;
  }

  _st_air++;
  hour.first++;
  _st_type[type]++;
  _st_route[route]++;
  _st_snr4_sum += (int8_t)frame[1];
  _st_rssi_sum += (int8_t)frame[2];
  _st_bytes += (int64_t)n;

  // Who did the radio actually hear transmit this? For a flood packet it is the last repeater in
  // the path, or the sender itself when the path is empty. A direct-route packet does not say.
  std::string key;
  if (!parsed) key = "bad";
  else if (type == 9) key = "trace";
  else if (!flood) key = "direct";
  else if (hops > 0) key = "hop:" + hexOf(path + (size_t)(hops - 1) * hash_size, hash_size);
  else {
    _st_first_hand++;
    if (type == 4 && payload_len >= 32) key = "key:" + hexOf(payload, 32);
    else if ((type <= 2 || type == 8) && payload_len >= 2) key = "src:" + hexOf(payload + 1, 1);
    else key = "unknown";
  }
  std::map<std::string, Heard>::iterator it = _st_heard.find(key);
  if (it == _st_heard.end()) {
    if (_st_heard.size() >= STATS_MAX_HEARD) return;
    Heard h = { 0, 0, 0, 0 };
    it = _st_heard.insert(std::make_pair(key, h)).first;
  }
  it->second.n++;
  it->second.snr4_sum += (int8_t)frame[1];
  it->second.rssi_sum += (int8_t)frame[2];
  it->second.last = now;
}

// One record per line, the same text on disk and for the page:
//   S since on_air from_cohost first_hand bytes snr4_sum rssi_sum
//   C cohost_public_key
//   Y type count      R route count      H hour on_air from_cohost
//   N transmitter count snr4_sum rssi_sum last_heard
std::string WebCompanionInterface::statsText() const {
  char line[160];
  std::string out = "V 1\n";
  snprintf(line, sizeof(line), "S %u %u %u %u %lld %lld %lld\n", _st_since, _st_air, _st_loop, _st_first_hand,
           (long long)_st_bytes, (long long)_st_snr4_sum, (long long)_st_rssi_sum);
  out += line;
  if (!_st_cohost.empty()) out += "C " + _st_cohost + "\n";
  for (int i = 0; i < 16; i++) {
    if (_st_type[i]) { snprintf(line, sizeof(line), "Y %d %u\n", i, _st_type[i]); out += line; }
  }
  for (int i = 0; i < 4; i++) {
    if (_st_route[i]) { snprintf(line, sizeof(line), "R %d %u\n", i, _st_route[i]); out += line; }
  }
  for (std::map<uint32_t, std::pair<uint32_t, uint32_t> >::const_iterator it = _st_hours.begin(); it != _st_hours.end(); ++it) {
    snprintf(line, sizeof(line), "H %u %u %u\n", it->first, it->second.first, it->second.second);
    out += line;
  }
  for (std::map<std::string, Heard>::const_iterator it = _st_heard.begin(); it != _st_heard.end(); ++it) {
    snprintf(line, sizeof(line), "N %s %u %d %d %u\n", it->first.c_str(), it->second.n, it->second.snr4_sum, it->second.rssi_sum, it->second.last);
    out += line;
  }
  return out;
}

void WebCompanionInterface::statsLoad() {
  std::string text;
  if (_data_dir.empty() || !readFile(dataPath(STATS_FILE), text) || text.empty()) return;
  statsReset();
  size_t pos = 0;
  while (pos < text.size()) {
    size_t eol = text.find('\n', pos);
    if (eol == std::string::npos) eol = text.size();
    std::string line = text.substr(pos, eol - pos);
    pos = eol + 1;
    if (line.size() < 3) continue;
    const char* v = line.c_str() + 2;
    unsigned a = 0, b = 0, c = 0, d = 0;
    long long x = 0, y = 0, z = 0;
    int p = 0, q = 0;
    char key[80];
    switch (line[0]) {
      case 'S':
        if (sscanf(v, "%u %u %u %u %lld %lld %lld", &a, &b, &c, &d, &x, &y, &z) == 7) {
          _st_since = a; _st_air = b; _st_loop = c; _st_first_hand = d; _st_bytes = x; _st_snr4_sum = y; _st_rssi_sum = z;
        }
        break;
      case 'C': _st_cohost = v; break;
      case 'Y': if (sscanf(v, "%d %u", &p, &a) == 2 && p >= 0 && p < 16) _st_type[p] = a; break;
      case 'R': if (sscanf(v, "%d %u", &p, &a) == 2 && p >= 0 && p < 4) _st_route[p] = a; break;
      case 'H': if (sscanf(v, "%u %u %u", &a, &b, &c) == 3) _st_hours[a] = std::make_pair((uint32_t)b, (uint32_t)c); break;
      case 'N':
        if (sscanf(v, "%79s %u %d %d %u", key, &a, &p, &q, &b) == 5 && _st_heard.size() < STATS_MAX_HEARD) {
          Heard h = { a, p, q, b };
          _st_heard[key] = h;
        }
        break;
    }
  }
  _st_dirty = false;
}

void WebCompanionInterface::statsSave(unsigned long now, bool force) {
  if (_data_dir.empty() || !_st_dirty) return;
  if (!force && now - _st_saved_at < STATS_SAVE_MILLIS) return;
  std::string text = statsText();
  if (!writeFileAtomic(dataPath(STATS_FILE), text.data(), text.size())) {
    fprintf(stderr, "web: cannot save statistics to %s: %s\n", dataPath(STATS_FILE).c_str(), strerror(errno));
  }
  _st_saved_at = now;
  _st_dirty = false;
}

// The side record for a message frame: the repeaters it came through (0xF0, path_len, path) when it was a flood, and
// when the Yagi radio heard it (0xF6, src, main snr x4, Yagi snr x4, Yagi rssi). Either part may be missing.
void WebCompanionInterface::notePath(const uint8_t frame[], size_t len, uint8_t path_len, const uint8_t path[], const RxSourceInfo* rx) {
  size_t n = (size_t)(path_len & 63) * ((path_len >> 6) + 1);
  bool has_rx = rx != NULL && (rx->src == 1 || rx->src == 2);
  if (n > 64 || len == 0 || (n == 0 && !has_rx)) return;
  std::string rec;
  if (n != 0) {
    rec.push_back((char)PUSH_CODE_WEB_MSG_PATH);
    rec.push_back((char)path_len);
    rec.append((const char*)path, n);
  }
  if (has_rx) {
    rec.push_back((char)PUSH_CODE_WEB_MSG_RX);
    rec.push_back((char)rx->src);
    rec.push_back((char)rx->main_snr4);
    rec.push_back((char)rx->yagi_snr4);
    rec.push_back((char)rx->yagi_rssi);
  }
  _paths.push_back(std::make_pair(std::string((const char*)frame, len), rec));
  if (_paths.size() > MAX_NOTED_PATHS) _paths.pop_front();
}

bool WebCompanionInterface::takePath(const uint8_t frame[], size_t len, std::string& rec) {
  for (size_t i = 0; i < _paths.size(); i++) {
    if (_paths[i].first.size() == len && memcmp(_paths[i].first.data(), frame, len) == 0) {
      rec = _paths[i].second;
      _paths.erase(_paths.begin() + i);
      return true;
    }
  }
  return false;
}

static void wsAppend(std::string& out, const uint8_t src[], size_t len) {
  out.push_back((char)0x82);   // FIN + binary
  if (len < 126) {
    out.push_back((char)len);
  } else {
    out.push_back((char)126);
    out.push_back((char)(len >> 8));
    out.push_back((char)(len & 0xFF));
  }
  out.append((const char*)src, len);
}

// ---------------------------------------------------------------- outbox, history writer, settings

static uint32_t le32At(const uint8_t* p) { return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

// A frame the node did not write, for the page that is connected (if any)
void WebCompanionInterface::pushToPage(const std::string& frame) {
  Conn* ws = wsConn();
  if (ws == NULL) return;
  wsAppend(ws->out, (const uint8_t*)frame.data(), frame.size());
  flushConn(*ws);
}

// Append a line of the service's own to the history and tell the page. The page needs nothing else
// to know the message changed; a page that is not there reads the history when it comes.
uint32_t WebCompanionInterface::historyLine(const std::string& line) {
  uint32_t seq = 0;
  std::string text = _hist.stamp(line, &seq);
  if (!appendFile(dataPath(HISTORY_FILE), text.data(), text.size())) {
    fprintf(stderr, "web: cannot write %s in %s: %s\n", HISTORY_FILE, _data_dir.c_str(), strerror(errno));
  }
  std::string push(1, (char)PUSH_CODE_WEB_HISTORY);
  push.append(text, 0, text.size() - 1);   // without its end of line
  pushToPage(push);
  return seq;
}

bool WebCompanionInterface::OutPort::enqueue(const std::string& frame, DoneFn done) {
  return _w._arb.submitService(frame, done, nowMillis());
}
uint64_t WebCompanionInterface::OutPort::nowMs() { return monoMillis64(); }
uint64_t WebCompanionInterface::OutPort::wallMs() {
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  return (uint64_t)ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000ULL;
}
void WebCompanionInterface::OutPort::pathChanged(const uint8_t key[32]) {
  std::string f(1, (char)PUSH_CODE_PATH_UPDATED);   // the page's existing handler looks at its contacts again
  f.append((const char*)key, 32);
  _w.pushToPage(f);
}
void WebCompanionInterface::OutPort::log(const std::string& line) { fprintf(stderr, "web: %s\n", line.c_str()); }

// the same for what the service does with received messages and channel messages
static uint64_t wallMillis64() {
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  return (uint64_t)ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000ULL;
}
bool WebCompanionInterface::NodePort::enqueue(const std::string& frame, DoneFn done) { return _w._arb.submitService(frame, done, nowMillis()); }
uint64_t WebCompanionInterface::NodePort::nowMs() { return monoMillis64(); }
uint64_t WebCompanionInterface::NodePort::wallMs() { return wallMillis64(); }
void WebCompanionInterface::NodePort::pathChanged(const uint8_t key[32]) {
  std::string f(1, (char)PUSH_CODE_PATH_UPDATED);   // the page's existing handler looks at its contacts again
  f.append((const char*)key, 32);
  _w.pushToPage(f);
}
std::string WebCompanionInterface::NodePort::newId() {
  uint8_t b[6];
  FILE* f = fopen("/dev/urandom", "rb");
  size_t got = f ? fread(b, 1, sizeof(b), f) : 0;
  if (f) fclose(f);
  if (got != sizeof(b)) {   // (cannot really happen) fall back on the clock
    uint64_t t = monoMillis64() * 2654435761ULL + (uint64_t)getpid();
    for (size_t i = 0; i < sizeof(b); i++) { b[i] = (uint8_t)(t >> (8 * i)); }
  }
  return hexOf(b, sizeof(b));
}
void WebCompanionInterface::NodePort::log(const std::string& line) { fprintf(stderr, "web: %s\n", line.c_str()); }
bool WebCompanionInterface::ChanPort::enqueue(const std::string& frame, DoneFn done) { return _w._arb.submitService(frame, done, nowMillis()); }
uint64_t WebCompanionInterface::ChanPort::nowMs() { return monoMillis64(); }
uint64_t WebCompanionInterface::ChanPort::wallMs() { return wallMillis64(); }
void WebCompanionInterface::ChanPort::ownDatagram(const std::string& cid, const std::string& data_hex) {
  _w._incoming.noteOwnDatagram(cid, data_hex, (uint32_t)(wallMillis64() / 1000));   // its copy heard back is not a message received
}
void WebCompanionInterface::ChanPort::log(const std::string& line) { fprintf(stderr, "web: %s\n", line.c_str()); }

// A command of the page was answered: what it changed on the node is something the service keeps track of
void WebCompanionInterface::observePageCommand(const std::string& cmd, const std::vector<std::string>& replies) {
  _cache.onPageCommand(cmd, replies);
}

// The node's name, channels and contacts are known: the old inbox, if there is one, is filed into the
// history, and the sync of received messages can begin.
void WebCompanionInterface::startIncoming() {
  std::string inbox;
  if (readFile(dataPath(INBOX_FILE), inbox) && !inbox.empty()) {
    unsigned n = _incoming.importInbox(inbox);
    fprintf(stderr, "web: %u message(s) from the inbox of the earlier version were filed into the history\n", n);
  }
  if (::unlink(dataPath(INBOX_FILE).c_str()) != 0 && errno != ENOENT) {
    fprintf(stderr, "web: cannot remove %s in %s: %s\n", INBOX_FILE, _data_dir.c_str(), strerror(errno));
  }
  _incoming.start();
}

int WebCompanionInterface::routeTries() const {
  return _route_tries_pref >= 0 ? _route_tries_pref : _route_tries_default;
}

void WebCompanionInterface::prefsLoad() {
  _route_tries_pref = -1;
  _yagi_mode_pref = false;
  std::string text;
  if (_data_dir.empty() || !readFile(dataPath(PREFS_FILE), text) || text.empty()) return;
  JsonDocument d;
  if (deserializeJson(d, text) != DeserializationError::Ok) {
    fprintf(stderr, "web: cannot read %s, using the defaults\n", PREFS_FILE);
    return;
  }
  int v = d["route_tries"] | -1;
  if (v == 0 || v == 3 || v == 4 || v == 5) _route_tries_pref = v;
  _yagi_mode_pref = d["yagi_mode"] | false;
}

// At start: where the history stands, what the outbox still has to do, and the messages that
// were in flight when the node last stopped without the outbox knowing.
void WebCompanionInterface::historyStart() {
  if (_data_dir.empty()) return;
  std::string text;
  if (readFile(dataPath(HISTORY_FILE), text)) {
    _hist.scan(text);
    _incoming.loadHistory(text);   // what was filed already, for telling a message that comes again
  }
  std::string saved;
  if (readFile(dataPath(OUTBOX_FILE), saved) && !saved.empty() && !_outbox.load(saved)) {
    fprintf(stderr, "web: cannot read %s, starting with no messages in flight\n", OUTBOX_FILE);
  }
  if (readFile(dataPath(CHAN_OUTBOX_FILE), saved) && !saved.empty() && !_chans.load(saved)) {
    fprintf(stderr, "web: cannot read %s, starting with no channel messages in flight\n", CHAN_OUTBOX_FILE);
  }
  // the outbox file may be up to a second behind the history: what the history says is over is over
  _outbox.reconcile([this](const std::string& id, std::string& st) { return _hist.latestState(id, st); });
  _chans.reconcile([this](const std::string& id, std::string& st) { return _hist.latestState(id, st); });
  unsigned closed = 0;
  std::string lines = _hist.closeOrphans([this](const std::string& id) { return _outbox.known(id) || _chans.known(id); }, &closed);
  if (!lines.empty() && !appendFile(dataPath(HISTORY_FILE), lines.data(), lines.size())) {
    fprintf(stderr, "web: cannot write %s in %s: %s\n", HISTORY_FILE, _data_dir.c_str(), strerror(errno));
  }
  if (closed) fprintf(stderr, "web: %u message(s) were in flight when the node last stopped and are closed in the history\n", closed);
}

void WebCompanionInterface::saveOutbox(unsigned long now) {
  if (!_outbox.takeSave()) return;
  std::string json = _outbox.serialize();
  if (!writeFileAtomic(dataPath(OUTBOX_FILE), json.data(), json.size())) {
    _outbox.saveFailed();
    if (_outbox_save_logged == 0 || now - _outbox_save_logged > 60000) {
      fprintf(stderr, "web: cannot save %s in %s: %s\n", OUTBOX_FILE, _data_dir.c_str(), strerror(errno));
      _outbox_save_logged = now ? now : 1;
    }
  }
}

void WebCompanionInterface::saveChanOutbox(unsigned long now) {
  if (!_chans.takeSave()) return;
  std::string json = _chans.serialize();
  if (!writeFileAtomic(dataPath(CHAN_OUTBOX_FILE), json.data(), json.size())) {
    _chans.saveFailed();
    if (_chans_save_logged == 0 || now - _chans_save_logged > 60000) {
      fprintf(stderr, "web: cannot save %s in %s: %s\n", CHAN_OUTBOX_FILE, _data_dir.c_str(), strerror(errno));
      _chans_save_logged = now ? now : 1;
    }
  }
}

// The repeater that shares this radio passes on this node's floods like any other repeater, so a
// route learned from the answer can begin with it. Going through it gains nothing: it transmits
// from the same antenna, a moment later, what this node could have sent to the next repeater
// itself. So a newly learned route that starts with the co-hosted repeater is stored without it.
void WebCompanionInterface::dropCohostHop(const std::string& key) {
  if (_st_cohost.size() < 6) return;
  std::string ask(1, (char)30);   // CMD_GET_CONTACT_BY_KEY
  ask += key;
  _arb.submitService(ask, [this, key](const std::vector<std::string>& r) {
    // CONTACT: code, key (32), type, flags, path length, path (64), name (32), last advert, lat, lon, last modified
    if (r.empty() || r[0].size() < 144 || (uint8_t)r[0][0] != 3) return;
    uint8_t plen = (uint8_t)r[0][35];
    if (plen == 0xFF) return;
    size_t hops = plen & 63, size = (size_t)(plen >> 6) + 1;
    if (hops == 0 || hops * size > 64 || _st_cohost.size() < size * 2) return;
    static const char digits[] = "0123456789abcdef";
    std::string first;
    for (size_t i = 0; i < size; i++) { uint8_t b = (uint8_t)r[0][36 + i]; first.push_back(digits[b >> 4]); first.push_back(digits[b & 15]); }
    if (_st_cohost.compare(0, size * 2, first) != 0) return;
    std::string frame = r[0].substr(0, 144);
    frame[0] = (char)9;   // CMD_ADD_UPDATE_CONTACT: the contact as it is, with a shorter route
    frame[35] = (char)((plen & 0xC0) | (hops - 1));
    for (size_t i = 36; i < 100; i++) frame[i] = i + size < 100 ? r[0][i + size] : 0;
    for (size_t i = 36 + (hops - 1) * size; i < 100; i++) frame[i] = 0;
    _arb.submitService(frame, [this, key](const std::vector<std::string>& r2) {
      if (r2.empty() || r2[0].empty() || (uint8_t)r2[0][0] != 0) return;
      fprintf(stderr, "web: a learned route began with the repeater sharing this radio; stored it without that hop\n");
      std::string f(1, (char)PUSH_CODE_PATH_UPDATED);   // the page looks at the contact again
      f += key;
      pushToPage(f);
    }, nowMillis());
  }, nowMillis());
}

// POST /api/send, /api/retry, /api/cancel, /api/prefs (origin, key and data directory are checked already)
void WebCompanionInterface::handleApiPost(Conn& c, const std::string& path, const std::string& body) {
  JsonDocument d;
  if (body.size() > MAX_API_BODY || deserializeJson(d, body) != DeserializationError::Ok || !d.is<JsonObject>()) {
    respond(c, "400 Bad Request", "text/plain", "bad request\n", 12);
    return;
  }
  char out[96];
  if (path == "/api/prefs") {
    // route_tries and/or yagi_mode. A body with neither valid is refused as it always was (route_tries is the one
    // every older page sends).
    bool has_yagi = d["yagi_mode"].is<bool>();
    bool has_tries = d["route_tries"].is<int>();
    int v = has_tries ? d["route_tries"].as<int>() : -1;
    if ((has_tries || !has_yagi) && v != 0 && v != 3 && v != 4 && v != 5) {
      respond(c, "400 Bad Request", "text/plain", "route_tries must be 0, 3, 4 or 5\n", 33);
      return;
    }
    int tries = has_tries ? v : _route_tries_pref;
    bool yagi = has_yagi ? d["yagi_mode"].as<bool>() : _yagi_mode_pref;
    // the file holds route_tries (once set) and yagi_mode (only while on), so a node that never uses a Yagi writes the file it always did
    std::string file = "{";
    if (tries >= 0) file += "\"route_tries\":" + std::to_string(tries);
    if (yagi) file += std::string(tries >= 0 ? "," : "") + "\"yagi_mode\":true";
    file += "}\n";
    if (!writeFileAtomic(dataPath(PREFS_FILE), file.data(), file.size())) {
      fprintf(stderr, "web: cannot write %s in %s: %s\n", PREFS_FILE, _data_dir.c_str(), strerror(errno));
      respond(c, "500 Internal Server Error", "text/plain", "write failed\n", 13);
      return;
    }
    if (has_tries) _route_tries_pref = v;   // used by the next try that starts
    if (has_yagi) {
      if (yagi != _yagi_mode_pref) fprintf(stderr, "web: Yagi mode %s%s\n", yagi ? "ON" : "off", _yagi_configured ? "" : " (no Yagi radio is configured: it does nothing)");
      _yagi_mode_pref = yagi;   // handed to the radio by main()'s loop, which applies it to the next send
    }
    std::string resp = "{";
    if (has_tries) resp += "\"route_tries\":" + std::to_string(v);
    if (has_yagi) resp += std::string(has_tries ? "," : "") + "\"yagi_mode\":" + (yagi ? "true" : "false");
    resp += "}\n";
    respond(c, "200 OK", "application/json", resp.data(), resp.size());
    return;
  }

  std::string id = d["id"] | "";
  std::string cid = d["c"] | "", text = d["t"] | "";
  // a datagram request (a picture for a channel) has a "dt" that is not null; the page is not trusted to get it right
  bool dgram = path != "/api/cancel" && !d["dt"].isNull();
  std::string data = d["data"] | "";
  if (dgram && (!d["dt"].is<int>() || !d["data"].is<const char*>() || (!d["t"].isNull() && !(d["t"].is<const char*>() && text.empty()))
                || cid.compare(0, 3, "ch:") != 0)) {
    respond(c, "400 Bad Request", "text/plain", "bad message\n", 12);
    return;
  }
  int dti = dgram ? d["dt"].as<int>() : 0;
  uint16_t dt = (dti > 0 && dti <= 0xFFFF) ? (uint16_t)dti : 0;   // (out of range: 0, which addData refuses)
  uint32_t seq = 0;
  WebOutbox::Status r;
  bool no_channel = false;
  // a channel message (its conversation is ch:<secret>) or a direct one: two outboxes, one set of limits
  bool chan = path == "/api/send" ? cid.compare(0, 3, "ch:") == 0
            : path == "/api/retry" ? (_chans.known(id) || (!_outbox.known(id) && cid.compare(0, 3, "ch:") == 0))
            : _chans.known(id);
  bool seen_before = id.size() == 12 && _hist.owned(id) && !_outbox.known(id) && !_chans.known(id);
  if (path == "/api/send" && seen_before) {
    r = WebOutbox::OUT_DUP;   // an id the outbox no longer holds but the history knows was handed over before: not sent again
  } else if (path == "/api/send" && _outbox.activeCount() + _chans.activeCount() >= WebOutbox::MAX_ACTIVE) {
    r = WebOutbox::OUT_FULL;
  } else if (chan) {
    WebChannelOutbox::Status cs = path == "/api/send"  ? (dgram ? _chans.addData(id, cid, dt, data, &seq) : _chans.add(id, cid, text, &seq))
                                : path == "/api/retry" ? (dgram ? _chans.retryData(id, cid, dt, data, &seq) : _chans.retry(id, cid, text, &seq))
                                                       : _chans.cancel(id);
    switch (cs) {
      case WebChannelOutbox::CH_OK:         r = WebOutbox::OUT_OK; break;
      case WebChannelOutbox::CH_DUP:        r = WebOutbox::OUT_DUP; break;
      case WebChannelOutbox::CH_FULL:       r = WebOutbox::OUT_FULL; break;
      case WebChannelOutbox::CH_NOT_FOUND:  r = WebOutbox::OUT_NOT_FOUND; break;
      case WebChannelOutbox::CH_CONFLICT:   r = WebOutbox::OUT_CONFLICT; break;
      case WebChannelOutbox::CH_NO_CHANNEL: r = WebOutbox::OUT_NOT_FOUND; no_channel = true; break;
      default:                              r = WebOutbox::OUT_BAD; break;
    }
  } else if (dgram) {
    r = WebOutbox::OUT_BAD;   // a datagram that would go to the direct outbox
  } else if (path == "/api/send") {
    r = _outbox.add(id, cid, text, &seq);
  } else if (path == "/api/retry") {
    r = _outbox.retry(id, cid, text, &seq);
  } else {
    r = _outbox.cancel(id);
  }
  int n;
  switch (r) {
    case WebOutbox::OUT_OK:
      n = seq ? snprintf(out, sizeof(out), "{\"ok\":true,\"s\":%u}\n", (unsigned)seq) : snprintf(out, sizeof(out), "{\"ok\":true}\n");
      respond(c, "200 OK", "application/json", out, n);
      break;
    case WebOutbox::OUT_DUP:
      n = snprintf(out, sizeof(out), "{\"ok\":true,\"dup\":true}\n");
      respond(c, "200 OK", "application/json", out, n);
      break;
    case WebOutbox::OUT_NOT_FOUND:
      if (no_channel) respond(c, "404 Not Found", "text/plain", "unknown channel\n", 16);
      else respond(c, "404 Not Found", "text/plain", "unknown message\n", 16);
      break;
    case WebOutbox::OUT_CONFLICT:  respond(c, "409 Conflict", "text/plain", "not in a state for that\n", 24); break;
    case WebOutbox::OUT_FULL:      respond(c, "429 Too Many Requests", "text/plain", "outbox full\n", 12); break;
    default:                       respond(c, "400 Bad Request", "text/plain", "bad message\n", 12); break;
  }
}

// Only a page that is still there can slow the node down: a stream nobody wants is drained at full speed.
bool WebCompanionInterface::isWriteBusy() const {
  if (!_arb.pageStreamLive()) return false;
  const Conn* ws = wsConn();
  return ws != NULL && ws->session == _arb.pageSession() && ws->out.size() > WS_WRITE_BUSY_BYTES;
}

size_t WebCompanionInterface::writeFrame(const uint8_t src[], size_t len) {
  if (len == 0 || len > MAX_FRAME_SIZE) return 0;
  Conn* ws = wsConn();
  WebArbiter::Route route = _arb.onFrame(src, len, nowMillis());

  if (route == WebArbiter::ROUTE_PUSH) {
    // the service hears about these whether or not a page is open
    if (src[0] == PUSH_CODE_SEND_CONFIRMED && len >= 9) _outbox.onSendConfirmed(le32At(src + 1), le32At(src + 5));
    if (src[0] == PUSH_CODE_MSG_WAITING) _incoming.wake();   // a message just arrived: fetch it now
    if (src[0] == PUSH_CODE_PATH_UPDATED || src[0] == 0x80 || src[0] == 0x8A || src[0] == 0x8F) _cache.onPush(src, len);
    if (src[0] == PUSH_CODE_PATH_UPDATED && len >= 33) dropCohostHop(std::string((const char*)src + 1, 32));
    if (src[0] == PUSH_CODE_LOG_RX_DATA) {   // every packet the node receives: count it, page or no page
      bool local = _is_loopback != NULL && _is_loopback();
      RxSourceInfo rx = { 0, 0, 0, 0, 0 };
      bool yagi = !local && _rx_probe != NULL && _rx_probe(rx) && rx.src != 0;
      if (len > 3) {
        _outbox.onRxPacket(src + 3, len - 3);   // an acknowledgement in it, from the radio or the co-hosted node, counts too
        _chans.onRxPacket(src + 3, len - 3, local);   // so does a repeater's copy of a channel message of ours
      }
      statsNote(src, len, local);
      packetNote(src, len, local, yagi ? &rx : NULL);
      if (ws == NULL) return len;
      if (local) {   // tell the page it did not come from the air
        uint8_t copy[MAX_FRAME_SIZE];
        memcpy(copy, src, len);
        copy[0] = PUSH_CODE_WEB_LOG_RX_LOCAL;
        wsAppend(ws->out, copy, len);
      } else if (yagi) {   // tell the page the Yagi heard it (alone or with the main radio)
        uint8_t copy[MAX_FRAME_SIZE + 3];
        bool both = rx.src == 2;
        copy[0] = PUSH_CODE_WEB_LOG_RX_SRC;
        copy[1] = both ? rx.main_snr4 : src[1];   // the figures of the one radio that heard it, or main's when both did
        copy[2] = both ? rx.main_rssi : src[2];
        copy[3] = rx.src;
        copy[4] = both ? rx.yagi_snr4 : src[1];
        copy[5] = both ? rx.yagi_rssi : src[2];
        memcpy(copy + 6, src + 3, len - 3);
        wsAppend(ws->out, copy, len + 3);
      } else {
        wsAppend(ws->out, src, len);
      }
      flushConn(*ws);
      return len;
    }
    if (ws == NULL) return src[0] == PUSH_CODE_MSG_WAITING ? len : 0;
    wsAppend(ws->out, src, len);
    flushConn(*ws);
    return len;
  }

  // The node keeps the last 8 codes it handed out for plain texts; a page that sends by itself (an
  // older one) uses them up too, and the outbox has to know to keep its own from being pushed out.
  if (src[0] == RESP_CODE_SENT && len >= 10 && _arb.windowOwner() == WebArbiter::OWNER_PAGE) {
    const std::string& cmd = _arb.windowFrame();
    if (cmd.size() >= 2 && (uint8_t)cmd[0] == CMD_SEND_TXT_MSG && cmd[1] == 0) _outbox.noteForeignCode(le32At(src + 2));
  }

  if (route == WebArbiter::ROUTE_STREAM_SERVICE) {   // the contact list this service asked for
    _cache.onStreamFrame(std::string((const char*)src, len));
    return len;
  }

  // Messages are the service's: it asks the node for them (SYNC_NEXT_MESSAGE) and files them from the
  // reply (see WebIncoming). One that turns up in a window that is not the service's sync, which
  // should not happen, is filed all the same rather than lost.
  bool message = isMessageFrame(src[0]);
  if (message) {
    if (route != WebArbiter::ROUTE_SERVICE) _incoming.onMessageFrame(std::string((const char*)src, len));
    return len;
  }

  bool to_page = false;
  switch (route) {
    case WebArbiter::ROUTE_PAGE:
      to_page = ws != NULL && ws->session == _arb.pageSession();
      break;
    case WebArbiter::ROUTE_UNEXPECTED:   // already logged; the page gets it as it always did
      to_page = ws != NULL;
      break;
    default:                             // an answer to the service, to a page that has gone, or contact data nobody wants
      break;
  }
  if (!to_page) return route == WebArbiter::ROUTE_SERVICE || route == WebArbiter::ROUTE_ORPHAN ? len : 0;
  wsAppend(ws->out, src, len);
  flushConn(*ws);
  return len;
}

size_t WebCompanionInterface::checkRecvFrame(uint8_t dest[]) {
  std::string frame;
  if (!_arb.next(frame, nowMillis())) return 0;
  if ((uint8_t)frame[0] == CMD_SYNC_NEXT_MESSAGE && _arb.windowOwner() == WebArbiter::OWNER_PAGE) {
    // The service fetches the node's messages itself, so the node never sees this. A page that still asks (a
    // stale one) is told there are none, in its turn among its own commands, and the window is closed at
    // once: nothing the node writes in this pass is its reply.
    const uint8_t no_more = RESP_CODE_NO_MORE_MESSAGES;
    writeFrame(&no_more, 1);
    _arb.closeWindow();
    return 0;
  }
  memcpy(dest, frame.data(), frame.size());
  return frame.size();
}

#endif
