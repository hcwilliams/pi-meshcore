#!/usr/bin/env python3
"""Does the suite notice regressions? Each mutant is a small deliberate break in a COPY of the code
(the sources are never touched). It must make the tests fail.

Page mutants: the page script extracted from companion_page.inc into a temp dir; the named page tests
and contract scenarios run against it.

Service mutants: copies of src/helpers/linux/WebOutbox.cpp, WebHistory.cpp, WebChannelOutbox.cpp, WebIncoming.cpp
and WebArbiter.cpp, compiled with their unit tests (test/test_web_outbox, test_web_channel, test_web_incoming,
test_web_arbiter) by g++ directly, outside PlatformIO. The logic the page used to hold (tries, route fallback, ack
matching, channel resend, filing of received messages, route learning) lives there now. The contract scenarios are
not run against a mutated service: that would mean a full rebuild of the daemon for each one.

  mutants.py [name-filter ...]
"""
import os, re, shutil, subprocess, sys, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'lib'))
import mc

SUITE = mc.SUITE
# name, (old, new), page test files, contract scenario filters
MUTANTS = [
    # (removing the page's skipStale is no longer a mutant: the arbiter discards a gone session's contact stream, so the page
    #  never sees a stale frame and the break changes nothing; page/session.js asserts that none arrives)
    ('an element id the HTML lacks', ("$('nbdrop').textContent = now.pathLen", "$('nbdropx').textContent = now.pathLen"),
     ['startup', 'drop'], []),
    # the page's side of direct and channel messages: it hands them over and shows the lines the node writes
    ('a message is not handed to the node', ("handOver('/api/send', { id: m.id, c: m.cid, t: m.t }, m);", "handOver('/api/sendx', { id: m.id, c: m.cid, t: m.t }, m);"),
     ['dm', 'channel'], []),
    ('the page files the message it handed over itself', ("addMsg(state.sel, m, true);\n    handOver('/api/send', { id: m.id, c: m.cid, t: m.t }, m);", "addMsg(state.sel, m);\n    handOver('/api/send', { id: m.id, c: m.cid, t: m.t }, m);"),
     ['dm', 'channel'], []),
    ('a channel message goes the old way (the page sends it)', ("  if (!m.cli) {\n    // the node delivers it: its first line replaces", "  if (t.c && !m.cli) {\n    // the node delivers it: its first line replaces"),
     ['channel'], []),
    ('retry does not say what the message is', ("{ id: m.id, c: m.cid, dt: 288, data: m.data } : { id: m.id, c: m.cid, t: m.t }, m);", "{ id: m.id, c: m.cid, dt: 288, data: m.data } : { id: m.id }, m);"),
     ['dm', 'channel'], []),
    ('no Cancel for a channel message still being listened for', ("const listening = m.st === 'chsent' && !m.rep && !m.quiet && String(m.cid || '').startsWith('ch:');", "const listening = false;"),
     ['channel'], []),
    ('the page asks the node for messages again', ("    case PUSH.WEB_HISTORY: if (histLoaded)", "    case PUSH.MSG_WAITING: cmd([CMD.SYNC_NEXT]); break;\n    case PUSH.WEB_HISTORY: if (histLoaded)"),
     ['incoming'], []),
    ('lines the history already holds are applied again', ("if (rec.s <= histSeq) return;", "if (false) return;"),
     ['ack'], []),
    ('lines pushed before the history is read are applied at once', ("case PUSH.WEB_HISTORY: if (histLoaded) applyHistoryPush(f); else histBuf.push(f); break;", "case PUSH.WEB_HISTORY: applyHistoryPush(f); break;"),
     ['ack'], []),
    ('the node\'s own messages are turned into unknown at load', ("&& !m.ob) m.st = 'unknown';", ") m.st = 'unknown';"),
     ['history'], []),
    ('unread ignores the sequence numbers', ("seen !== null && typeof rec.s === 'number' && rec.s > seen", "false"),
     ['node'], []),
    ('compaction without base', ("'&replace=1&base=' + seq", "'&replace=1'"),
     ['history'], []),
    ('a new page revision is ignored', ("if (s.rev !== undefined && s.rev !== PAGE_REV) reloadForNewPage();", ""),
     ['node'], []),
    ('route tries kept in this browser again', ("body: JSON.stringify({ route_tries: v })", "body: JSON.stringify({ route_tries: 4 })"),
     ['node'], []),
    # MCOimg pictures
    ('a picture message is shown as its text', ("b.append(mcoimgBody(m) || msgText(m.t));", "b.append(msgText(m.t));"),
     ['mcoimg'], []),
    ('prose with a space is taken for a picture text (the Base91 character check is dropped)', ("if (d < 0) return null;\n      if (v < 0) v = d;", "if (d < 0) continue;\n      if (v < 0) v = d;"),
     ['mcoimg'], []),
    ('the transparent colour is drawn', ("const v = p.pixels[i], c = v < 0 || v === p.transparent ? null : tab[v];", "const v = p.pixels[i], c = v < 0 ? null : tab[v];"),
     ['mcoimg'], []),
    ('the conversation list shows the picture text', ("(mcoimgSummary(last) || last.t)", "last.t"),
     ['mcoimg'], []),
    ('a v4 vector command is called damaged, not unsupported', ("if (op !== 15) throw new McoErr('vector opcode', true);", "if (op !== 15) mcoBad('vector opcode');"),
     ['mcoimg'], []),
    ('padding bits are not checked', ("while (this.p & 7) if (this.read(1)) mcoBad('padding bit set');", "while (this.p & 7) this.read(1);"),
     ['mcoimg'], []),
    # MCOimg pictures: drawing and sending
    # (dropping the bounds container altogether is not caught: page/mcoimgsend.js bounds the two-rectangles drawing at 36 bytes and
    #  the encoder reaches 35 without the container, 25 with it. The box is mutated instead.)
    ('the box of a bounds container is one column too narrow', ("o.put(w - 1, mcoBl(W - x0 - 1));", "o.put(Math.max(0, w - 2), mcoBl(W - x0 - 1));"),
     ['mcoimgsend'], []),
    ('the channel budget ignores the node name', ("limit = 165 - mcoVarLen(nb) - nb - 1", "limit = 165 - 1"),
     ['mcoimgsend'], []),
    ('the nonce is not renewed after a Send', ("  picNonce = mcoimgNonce(picNonce);\n  $('picdlg').close();", "  $('picdlg').close();"),
     ['mcoimgsend'], []),
    ('a channel picture is sent as an im3: text', ("if (String(cid).startsWith('ch:')) return { id, c: cid, dt: 288,", "if (false) return { id, c: cid, dt: 288,"),
     ['mcoimgsend'], []),
    ('Retry of a picture posts a text', ("m.dt === 288 && typeof m.data === 'string' ? { id: m.id, c: m.cid, dt: 288, data: m.data }", "false ? { id: m.id, c: m.cid, dt: 288, data: m.data }"),
     ['mcoimgsend'], []),
    ('the Picture button shows for repeaters', ("$('picbtn').hidden = !t || !!(t.c && isManaged(t.c));", "$('picbtn').hidden = !t;"),
     ['mcoimgsend'], []),
    ('every picStroke call is an undo step', ("if (!st.stroking) { picPush(st); st.stroking = true; }", "if (true) { picPush(st); st.stroking = true; }"),
     ['mcoimgsend'], []),
    ('picFill is 8-connected', ("if (cx > 0 && st.pixels[i - 1] === from) { st.pixels[i - 1] = colour; stack[top++] = i - 1; n++; }",
     "if (cx > 0 && st.pixels[i - 1] === from) { st.pixels[i - 1] = colour; stack[top++] = i - 1; n++; }\n    for (const [dx, dy] of [[-1, -1], [1, -1], [-1, 1], [1, 1]]) { const nx = cx + dx, ny = cy + dy; if (nx >= 0 && ny >= 0 && nx < s && ny < s && st.pixels[ny * s + nx] === from) { st.pixels[ny * s + nx] = colour; stack[top++] = ny * s + nx; n++; } }"),
     ['mcoimgsend'], []),
    ('picScale covers instead of containing', ("const s = Math.min(size / sw, size / sh), dw", "const s = Math.max(size / sw, size / sh), dw"),
     ['mcoimgsend'], []),
    ('a long compactRle run is written with the escape', ("const cut = algo === 2 ? 276 : 127;\n    for (let i = 0; i < n; ) {\n      let j = i + 1;\n      while (j < n && sq[j] === sq[i]) j++;\n      for (let left = j - i; left > 0; ) {\n        const k = Math.min(left, cut);\n        o.put(loc[sq[i]], lb);\n        if (algo === 2) mcoRg(o, k - 1, n - i - 1); else mcoVu(o, k);",
     "const cut = algo === 2 ? 400 : 127;\n    for (let i = 0; i < n; ) {\n      let j = i + 1;\n      while (j < n && sq[j] === sq[i]) j++;\n      for (let left = j - i; left > 0; ) {\n        const k = Math.min(left, cut);\n        o.put(loc[sq[i]], lb);\n        if (algo === 2 && k > 276) { o.put(7, 3); o.put(((k - 1) & 127) | 128, 8); o.put((k - 1) >> 7, 8); } else if (algo === 2) mcoRg(o, k - 1, n - i - 1); else mcoVu(o, k);"),
     ['mcoimgsend'], []),
    ('implicit white is written in a compactBlock biColorMask', ("consider(1, 4, 4, 0, 0, (o) => { o.put(bg, gb); mcoBody(o, E, 4, reg, 0, null, bg, fg); });",
     "consider(1, 4, 4, 0, bg === 0 ? 1 : 0, (o) => { if (bg !== 0) o.put(bg, gb); mcoBody(o, E, 4, reg, 0, null, bg, fg); });"),
     ['mcoimgsend'], []),
]

# service mutants: (name, file, (old, new)), by the unit test suite that must catch them. Each suite is compiled once
# with the real sources, then once per mutant with one source changed.
CPP_SUITES = {
    'outbox': {'test': 'test/test_web_outbox/test_web_outbox.cpp', 'sources': ['WebOutbox.cpp', 'WebHistory.cpp'], 'extra': []},
    'channel': {'test': 'test/test_web_channel/test_web_channel.cpp', 'sources': ['WebChannelOutbox.cpp'], 'extra': ['src/Utils.cpp']},
    'incoming': {'test': 'test/test_web_incoming/test_web_incoming.cpp', 'sources': ['WebIncoming.cpp'], 'extra': []},
    'chandata': {'test': 'test/test_web_chandata/test_web_chandata.cpp', 'sources': ['WebChannelOutbox.cpp', 'WebIncoming.cpp'], 'extra': ['src/Utils.cpp']},
    'arbiter': {'test': 'test/test_web_arbiter/test_web_arbiter.cpp', 'sources': ['WebArbiter.cpp'], 'extra': []},
}
CPP_MUTANTS = [
    ('one more flood after the route is dropped', 'outbox', 'WebOutbox.cpp', ('FLOODS_AFTER_PURGE = 2;', 'FLOODS_AFTER_PURGE = 3;')),
    ('late confirmation not marked late', 'outbox', 'WebOutbox.cpp', ('m->late = m->st == FAIL || code != m->ack;', 'm->late = false;')),
    ('route tries setting ignored', 'outbox', 'WebOutbox.cpp', ('m.allowed = (uint8_t)_p.routeTries();', 'm.allowed = 4;')),
    ('no route reset before the floods', 'outbox', 'WebOutbox.cpp', ('bool purge = m.flood == 0 && m.allowed > 0 && m.on_route >= m.allowed;', 'bool purge = false;')),
    ('a flood waits only as long as the estimate says', 'outbox', 'WebOutbox.cpp', ('if (m->flood && wait < FLOOD_MIN_WAIT_MS) wait = FLOOD_MIN_WAIT_MS;', '')),
    ('the ring of the node\'s ack table is not respected', 'outbox', 'WebOutbox.cpp', ('if (!ringAllows()) return;', '')),
    ('more than four live messages', 'outbox', 'WebOutbox.cpp', ('if (!m.slot && live >= MAX_LIVE) continue;', '')),
    ('finished messages forgotten at once', 'outbox', 'WebOutbox.cpp', ('sinceS((int64_t)now, m.final_ms) >= LATE_WINDOW_MS', 'sinceS((int64_t)now, m.final_ms) >= 1')),
    ('a restored wait is not capped by its length', 'outbox', 'WebOutbox.cpp', ('if (left > m.wait_ms) left = m.wait_ms;', '')),
    ('multipart acknowledgements not recognised', 'outbox', 'WebOutbox.cpp', ('(payload[0] & 0x0F) == 3', 'false')),
    ('the page may overwrite the node\'s messages', 'outbox', 'WebHistory.cpp', ('if (!m["ob"].isNull()) return true;', '')),
    ('a stale compaction is not stopped by the owned ids', 'outbox', 'WebHistory.cpp', ('if (m["id"].is<const char*>() && _owned.count(m["id"].as<std::string>())) return true;', '')),
    ('messages in flight are not closed at start-up', 'outbox', 'WebHistory.cpp', ('if ((st != "sending" && st != "sent") || inOutbox(it->first)) continue;', 'continue;')),
    # channel messages
    ('channel message sent twice instead of three times', 'channel', 'WebChannelOutbox.cpp', ('m->relays.empty() && m->sends < MAX_SENDS', 'm->relays.empty() && m->sends < 2')),
    ('a copy from the co-hosted repeater counts as a relay', 'channel', 'WebChannelOutbox.cpp', ('if (loopback || len < 2 || _items.empty()) return;', 'if (len < 2 || _items.empty()) return;')),
    ('any packet of the right size counts as a relay (not the exact bytes)', 'channel', 'WebChannelOutbox.cpp', ('if (memcmp(m.expected.data(), payload, n) != 0) continue;', '')),
    ('the same repeater counted twice', 'channel', 'WebChannelOutbox.cpp', ('if (std::find(m.relays.begin(), m.relays.end(), tag) != m.relays.end()) continue;', '')),
    ('a direct-route packet counts as a relay', 'channel', 'WebChannelOutbox.cpp', ('if ((type != 5 && type != 6) || route > 1) return;', 'if (type != 5 && type != 6) return;')),
    ('a packet with no hops (our own, heard back) counts as a relay', 'channel', 'WebChannelOutbox.cpp', ('if (hops == 0 || i + hops * size > len) return;', 'if (i + hops * size > len) return;')),
    ('the resent packet is not the same (a new time)', 'channel', 'WebChannelOutbox.cpp', (': _p.groupPayload(secret, m.ts, name, m.text);', ': (m.ts += m.sends, _p.groupPayload(secret, m.ts, name, m.text));')),
    ('more than eight watches', 'channel', 'WebChannelOutbox.cpp', ('if (!m->slot && live >= MAX_WATCHES) continue;   // waits for a watch, in the order submitted', '')),
    ('a failed repeat fails the message', 'channel', 'WebChannelOutbox.cpp', ('} else if (m->sends == 0) {\n    fail(*m, "The node refused the message");', '} else if (true) {\n    fail(*m, "The node refused the message");')),
    ('sent before the node\'s name is known', 'channel', 'WebChannelOutbox.cpp', ('if (m.dt == 0 && !_p.selfName(name)) return;', 'if (m.dt == 0) _p.selfName(name);')),
    ('a channel that is gone is sent to anyway', 'channel', 'WebChannelOutbox.cpp', ('if (idx < 0) {   // the slot was cleared or given another channel since', 'if (false) {   // the slot was cleared or given another channel since')),
    ('cancel while listening keeps resending', 'channel', 'WebChannelOutbox.cpp', ('    std::string idc = m->id;\n    m->st = DONE;\n    m->slot = false;\n    line(*m);\n    erase(idc);', '    line(*m);')),
    # received messages
    ('duplicate incoming messages filed again', 'incoming', 'WebIncoming.cpp', ('if (!note(cid, messageKey(ts, from, text))) return false;   // seen before', '')),
    ('learned route not reversed', 'incoming', 'WebIncoming.cpp', ('tags.insert(tags.begin(), path_hex.substr(at, (size_t)ps * 2));', 'tags.push_back(path_hex.substr(at, (size_t)ps * 2));')),
    ('a stored route is overwritten', 'incoming', 'WebIncoming.cpp', ('|| (uint8_t)r[0][35] != 0xFF) { _learning.erase(key_hex); return; }', ') { _learning.erase(key_hex); return; }')),
    ('a route is learned from a command reply', 'incoming', 'WebIncoming.cpp', ('if (contact && txt_type == 0 && sender != NULL && hops_known) learnRoute', 'if (contact && sender != NULL && hops_known) learnRoute')),
    ('a path record for another message is used', 'incoming', 'WebIncoming.cpp', ('&& (uint8_t)(*path_rec)[1] == path_len) {', ') {')),
    ('invalid UTF-8 is passed on as it is', 'incoming', 'WebIncoming.cpp', ('else { out += FFFD; i++; }', 'else { out.push_back((char)b); i++; }')),
    ('the sync asks only once per message waiting', 'incoming', 'WebIncoming.cpp', ('      _want = true;   // there may be more\n', '')),
    ('the sync starts before the node\'s contacts are known', 'incoming', 'WebIncoming.cpp', ('if (!_active || _syncing || !_c.ready()) return;', 'if (!_active || _syncing) return;')),
    ('the author of a room post is not named', 'incoming', 'WebIncoming.cpp', ('from = ac ? WebNodeCache::cname(*ac, akey) : author;', 'from = author;')),
    ('channel text split at the wrong colon', 'incoming', 'WebIncoming.cpp', ('size_t cut = raw.find(": ");', 'size_t cut = raw.rfind(": ");')),
    ('the old inbox: a path record applies to every message after it', 'incoming', 'WebIncoming.cpp', ('    if (isMessageCode((uint8_t)rec[0]) && file(rec, has ? &path : NULL)) filed++;\n    has = false;', '    if (isMessageCode((uint8_t)rec[0]) && file(rec, has ? &path : NULL)) filed++;')),
    ('a name changed by the page is not noticed', 'incoming', 'WebIncoming.cpp', ('{ _name = cstr(b + 1, std::min<size_t>(cmd.size() - 1, MAX_NAME)); _have_name = true; }', '{ }')),
    ('the contact list is shown before it is complete', 'incoming', 'WebIncoming.cpp', ('if (parseContact((const uint8_t*)f.data(), f.size(), key, c)) _building[key] = c;', 'if (parseContact((const uint8_t*)f.data(), f.size(), key, c)) { _building[key] = c; _contacts[key] = c; }')),
    # channel datagrams (MCOimg pictures)
    ('a datagram of another data type is filed', 'incoming', 'WebIncoming.cpp', ('if (data_type != DATA_TYPE_MCO_ADVANCED) return false;', '')),
    ('the copy window is 299 s, not 300', 'incoming', 'WebIncoming.cpp', ('age <= (int64_t)DATAGRAM_COPY_S', 'age < (int64_t)DATAGRAM_COPY_S')),
    ('a datagram that was filed is filed again', 'incoming', 'WebIncoming.cpp', ('if (isDatagramCopy(cid, data_hex, ts)) return false;   // seen before', '')),
    ('the sync stops after a datagram', 'incoming', 'WebIncoming.cpp', ('c == RESP_CODE_CHANNEL_MSG_V3 ||\n         c == RESP_CODE_CHANNEL_DATA_RECV;', 'c == RESP_CODE_CHANNEL_MSG_V3;')),
    ('a datagram without a sender name has no sender', 'incoming', 'WebIncoming.cpp', ('if (!envelopeName(f + i, data_len, from) || from.empty()) from = "Unknown";', 'envelopeName(f + i, data_len, from);')),
    # channel datagrams sent by the service (MCOimg pictures)
    ('a picture waits for the node\'s name', 'chandata', 'WebChannelOutbox.cpp', ('if (m.dt == 0 && !_p.selfName(name)) return;', 'if (!_p.selfName(name)) return;')),
    ('a resend of a picture changes the data', 'chandata', 'WebChannelOutbox.cpp', ('    frame += m.data;\n  } else {', '    frame += m.data;\n    if (m.sends) frame[5] ^= 1;\n  } else {')),
    ('a group text with the picture\'s bytes counts as a relay', 'chandata', 'WebChannelOutbox.cpp', ('if (type != (m.dt ? 6 : 5)) continue;   // a text is a group text, a picture group data', '')),
    ('the 0x13 subtype check is dropped', 'chandata', 'WebChannelOutbox.cpp', ('if (p[i + name_len] != 0x13) return false;', '')),
    ('the limit is 166 bytes, not 165', 'chandata', 'WebChannelOutbox.cpp', ('data_hex.size() > 2 * MAX_DATA', 'data_hex.size() > 2 * MAX_DATA + 2')),
    ('the UTF-8 check of the name is dropped', 'chandata', 'WebChannelOutbox.cpp', ('if (!validUtf8(p + i, (size_t)name_len)) return false;', '')),
    ('ownDatagram is not called', 'chandata', 'WebChannelOutbox.cpp', ('if (m->dt) _p.ownDatagram(', 'if (false) _p.ownDatagram(')),
    ('retryData of an unknown id does not adopt it', 'chandata', 'WebChannelOutbox.cpp', ('  _items.push_back(n);\n  return restart(&_items.back(), first_seq);', '  return CH_NOT_FOUND;')),
    ('a picture in the file loses its data', 'chandata', 'WebChannelOutbox.cpp', ('      o["data"] = hexOf((const uint8_t*)m.data.data(), m.data.size());\n    }\n    o["ts"] = m.ts;', '      o["data"] = "";\n    }\n    o["ts"] = m.ts;')),
    ('noteOwnDatagram does nothing', 'chandata', 'WebIncoming.cpp', ('uint32_t ts_s) {\n  noteDatagram(cid, data_hex, ts_s);\n}', 'uint32_t ts_s) {\n}')),
    ('loadHistory ignores outgoing pictures', 'incoming', 'WebIncoming.cpp', ('if (std::string(m["d"] | "") == "o") {   // our own datagram', 'if (false) {   // our own datagram')),
    # the command arbiter
    ('a page command that finished is not reported to the observer', 'arbiter', 'WebArbiter.cpp', ('else if (w.owner == OWNER_PAGE && _observe) _observe(w.frame, replies);', '')),
]


def cpp_mutants(want):
    """Compile each suite of unit tests once with the real sources, then once per mutant with one source changed."""
    repo = mc.REPO
    inc = ['-std=c++17', '-I', os.path.join(repo, 'src'), '-I', os.path.join(repo, 'test/mocks'), '-I', os.path.join(repo, 'src/helpers/linux'),
           '-D', 'MESHCORE_HOST_TEST', '-I', os.path.join(repo, '.pio/libdeps/native/ArduinoJson/src'),
           '-I', os.path.join(repo, '.pio/libdeps/native/googletest/googletest/include'),
           '-I', os.path.join(repo, '.pio/libdeps/native/googletest/googletest'), '-pthread']
    gt = os.path.join(repo, '.pio/libdeps/native/googletest/googletest/src/gtest-all.cc')
    if not os.path.exists(gt):
        print('FAIL mutants :: service mutants :: googletest is not installed (run: pio test -e native -f test_web_outbox once)', flush=True)
        return 0, 1
    tmp = tempfile.mkdtemp(prefix='cppmut-', dir=os.environ.get('WEBTEST_TMP') or None)
    def cc(src, out):
        p = subprocess.run(['g++', '-c', '-O0'] + inc + [src, '-o', out], capture_output=True, text=True, timeout=600)
        if p.returncode:
            raise RuntimeError('compile failed: ' + p.stderr[-400:])
    gtest_o = os.path.join(tmp, 'gtest.o')
    cc(gt, gtest_o)
    def link_run(o):
        exe = os.path.join(tmp, 'tests')
        p = subprocess.run(['g++', '-pthread'] + list(o.values()) + ['-o', exe], capture_output=True, text=True, timeout=300)
        if p.returncode:
            raise RuntimeError('link failed: ' + p.stderr[-400:])
        r = subprocess.run([exe], capture_output=True, text=True, timeout=300)
        return r.returncode, [l for l in r.stdout.splitlines() if l.startswith('[  FAILED  ]')]
    killed = survived = 0
    for suite, spec in CPP_SUITES.items():
        mine = [m for m in CPP_MUTANTS if m[1] == suite and (not want or any(w in m[0] for w in want))]
        if not mine:
            continue
        objs = {'gtest': gtest_o}
        try:
            srcs = [('test', os.path.join(repo, spec['test']))] + [(f[:-4], os.path.join(repo, 'src/helpers/linux', f)) for f in spec['sources']] \
                   + [(os.path.basename(f)[:-4], os.path.join(repo, f)) for f in spec['extra']]
            for name, src in srcs:
                objs[name] = os.path.join(tmp, suite + '-' + name + '.o')
                cc(src, objs[name])
            rc, _ = link_run(objs)
        except RuntimeError as e:
            print('FAIL mutants :: service mutants (%s) :: %s' % (suite, e), flush=True)
            survived += len(mine)
            continue
        if rc:
            print('FAIL mutants :: service mutants (%s) :: the unit tests fail without any mutation' % suite, flush=True)
            survived += len(mine)
            continue
        for name, _, fname, (old, new) in mine:
            path = os.path.join(repo, 'src/helpers/linux', fname)
            src = open(path, encoding='utf8').read()
            if src.count(old) != 1:
                print('FAIL mutants :: service: %s :: the text to mutate is not in %s exactly once (%d): update mutants.py' % (name, fname, src.count(old)), flush=True)
                survived += 1
                continue
            mpath = os.path.join(tmp, fname)
            open(mpath, 'w', encoding='utf8').write(src.replace(old, new))
            o = dict(objs)
            o[fname[:-4]] = os.path.join(tmp, 'mutant.o')
            try:
                cc(mpath, o[fname[:-4]])
                rc, failed = link_run(o)
            except RuntimeError as e:
                print('FAIL mutants :: service: %s :: %s' % (name, e), flush=True)
                survived += 1
                continue
            if rc:
                killed += 1
                print('PASS mutants :: service: %s :: caught by %d failing test(s), e.g. %s' % (name, len(failed), failed[0][13:100] if failed else '?'), flush=True)
            else:
                survived += 1
                print('FAIL mutants :: service: %s :: SURVIVED (all unit tests passed)' % name, flush=True)
    shutil.rmtree(tmp, ignore_errors=True)
    return killed, survived


def page_script():
    inc = open(mc.PAGE_INC, encoding='utf8').read()
    html = re.search(r'R"MCWEB\((.*)\)MCWEB"', inc, re.S).group(1)
    return max(re.findall(r'<script>(.*?)</script>', html, re.S), key=len)


def count(cmd, env=None):
    p = subprocess.run(cmd, capture_output=True, text=True, env=dict(os.environ, **(env or {})), timeout=900)
    fails = [l for l in p.stdout.splitlines() if l.startswith('FAIL')]
    passes = [l for l in p.stdout.splitlines() if l.startswith('PASS')]
    return passes, fails


def main():
    want = [a for a in sys.argv[1:] if not a.startswith('--')]
    src = page_script()
    tmp = tempfile.mkdtemp(prefix='mutants-', dir=os.environ.get('WEBTEST_TMP') or None)
    survived = killed = 0
    for name, (old, new), pages, scenarios in MUTANTS:
        if want and not any(w in name for w in want):
            continue
        if src.count(old) != 1:
            print('FAIL mutants :: %s :: the text to mutate is not in the page exactly once (%d): update mutants.py' % (name, src.count(old)), flush=True)
            survived += 1
            continue
        path = os.path.join(tmp, 'mutant.js')
        open(path, 'w', encoding='utf8').write(src.replace(old, new))
        hits = []
        if pages:
            _, f = count([sys.executable, os.path.join(SUITE, 'run_page.py'), '--script', path] + pages)
            hits += f
        if scenarios:
            _, f = count([sys.executable, os.path.join(SUITE, 'contract', 'test_contract.py')] + scenarios, {'WEBTEST_PAGE_SCRIPT': path})
            hits += f
        if hits:
            killed += 1
            print('PASS mutants :: %s :: caught by %d failing test(s), e.g. %s' % (name, len(hits), hits[0][5:][:160]), flush=True)
        else:
            survived += 1
            print('FAIL mutants :: %s :: SURVIVED (page %s, contract %s all passed)' % (name, pages, scenarios), flush=True)
    os.unlink(os.path.join(tmp, 'mutant.js')) if os.path.exists(os.path.join(tmp, 'mutant.js')) else None
    os.rmdir(tmp)
    k2, s2 = cpp_mutants(want)
    killed += k2
    survived += s2
    print('SUMMARY mutants passes=%d fails=%d skipped=0' % (killed, survived), flush=True)
    sys.exit(min(survived, 100))


if __name__ == '__main__':
    main()
