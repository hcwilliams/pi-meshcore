#!/usr/bin/env python3
"""Page-logic tests: each page/*.js file runs in its own harness against its own fresh fixture node.

  run_page.py [--script mutated_page.js] [--port 8092] [name-filter ...]
"""
import glob, os, subprocess, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'lib'))
import mc, fakehub, tempfile, shutil

SUITE = mc.SUITE


def count_contacts(node):
    s = node.session()
    s.hello()
    n, lst, end = s.contacts()
    s.close()
    assert n == len(lst) and end[0] == mc.RESP_END_OF_CONTACTS
    return n


# Checks run after a page test file, on a file it wrote with T.out(): {test file: (file name, command, what it shows)}.
# The command gets the file's path as its last argument and prints "checked N, failed F" last, after one
# "FAIL <case>: <why>" line per failure.
POST_CHECKS = {
    'mcoimgsend.js': ('mcoimg-encoded.json', ['python3', '-I', os.path.join(SUITE, 'fixture', 'mcoimg', 'check_encoded.py')],
                      'interop: every picture the encoder made reads back exactly with the independent reader (fixture/mcoimg/mcoimg_ref.py) and uses only fixture-proved constructs'),
}


def post_check(js, outdir):
    name = os.path.basename(js)
    if name not in POST_CHECKS:
        return []
    fname, cmd, what = POST_CHECKS[name]
    path = os.path.join(outdir, fname)
    if not os.path.isfile(path):
        return ['FAIL %s :: %s :: no %s was written (the encoder is not there, or the test that writes it failed)' % (name, what, fname)]
    try:
        p = subprocess.run(cmd + [path], capture_output=True, text=True, timeout=600)
    except subprocess.TimeoutExpired:
        return ['FAIL %s :: %s :: the check timed out' % (name, what)]
    lines = p.stdout.splitlines()
    fails = [l[5:] for l in lines if l.startswith('FAIL ')]
    last = lines[-1] if lines else '(no output) ' + p.stderr[-300:].replace('\n', ' | ')
    if p.returncode == 0 and not fails:
        return ['PASS %s :: %s (%s)' % (name, what, last)]
    return ['FAIL %s :: %s :: %s; %s' % (name, what, last, ' | '.join(fails[:5]))]


def run_file(js, port, script=None, extra_env=None):
    # a fake radio that hears nothing: without one the node holds every packet and refuses sends once its pool is full
    hub = fakehub.FakeHub()
    hub.route = hub.drop_all
    sockdir = tempfile.mkdtemp(prefix='h', dir=os.environ.get('WEBTEST_TMP') or None)
    node = mc.Node('page-' + os.path.basename(js)[:-3], port, fixture=mc.FIXTURE_NODE, hub_sock=hub.add_port('n', os.path.join(sockdir, 'n.sock'))).start()
    lines, rc = [], 1
    outdir = tempfile.mkdtemp(prefix='o', dir=os.environ.get('WEBTEST_TMP') or None)
    try:
        hub.wait_connected('n', 10)
        env = dict(os.environ, TZ='UTC', EXPECT_CONTACTS=str(count_contacts(node)), WEBTEST_OUT=outdir, **(extra_env or {}))
        time.sleep(0.3)   # let the counting session's close settle
        cmd = ['node', '--experimental-websocket', '--no-warnings', os.path.join(SUITE, 'lib', 'harness.js'), '--port', str(port), '--tests', os.path.join(SUITE, 'lib', 'page_helpers.js') + ',' + js]
        if script:
            cmd += ['--script', script]
        p = mc.track(subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env), 'harness')
        try:
            so, se = p.communicate(timeout=600)
        except subprocess.TimeoutExpired:
            mc.stop_proc(p)
            so, se = '', 'harness timed out'
        mc.stop_proc(p)
        rc = p.returncode
        for ln in so.splitlines():
            if ln.startswith(('PASS ', 'FAIL ')) or (os.environ.get('SHOWLOG') and ln.startswith('LOG ')):
                lines.append(ln)
        if not any(l.startswith('FAIL') for l in lines) and rc != 0:
            lines.append('FAIL %s :: harness :: exit %s %s' % (os.path.basename(js), rc, (se or '')[-500:].replace('\n', ' | ')))
        if not lines:
            lines.append('FAIL %s :: harness :: no results; stderr: %s' % (os.path.basename(js), (se or '')[-500:].replace('\n', ' | ')))
        lines += post_check(js, outdir)
    finally:
        node.cleanup()
        hub.close()
        shutil.rmtree(sockdir, ignore_errors=True)
        shutil.rmtree(outdir, ignore_errors=True)
    return lines


def main():
    args = sys.argv[1:]
    script, port = None, 8092
    if '--script' in args:
        i = args.index('--script'); script = os.path.abspath(args[i + 1]); del args[i:i + 2]
    if '--port' in args:
        i = args.index('--port'); port = int(args[i + 1]); del args[i:i + 2]
    want = [a for a in args if not a.startswith('--')]
    files = sorted(glob.glob(os.path.join(SUITE, 'page', '*.js')))
    if want and all(os.path.isfile(w) for w in want):   # explicit test files
        files, want = [os.path.abspath(w) for w in want], []
    if want:
        files = [f for f in files if any(w in os.path.basename(f) for w in want)]
    passes = fails = 0
    for js in files:
        for ln in run_file(js, port, script):
            if ln.startswith('LOG '):
                print(ln, flush=True)
                continue
            print('%s page/%s' % (ln[:4], ln[5:]), flush=True)
            if ln.startswith('PASS'):
                passes += 1
            else:
                fails += 1
    print('SUMMARY page passes=%d fails=%d skipped=0' % (passes, fails), flush=True)
    sys.exit(min(fails, 100))


if __name__ == '__main__':
    main()
