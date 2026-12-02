"""A very small test runner: one PASS/FAIL line per test, a summary line, exit code = failures."""
import os, sys, time, traceback

_tests = []


class Fail(AssertionError):
    pass


def test(name, slow=False):
    def deco(fn):
        _tests.append((name, fn, slow))
        return fn
    return deco


def eq(a, b, what=''):
    if a != b:
        raise Fail('%sgot %r, want %r' % (what + ': ' if what else '', a, b))


def ok(cond, what='not true'):
    if not cond:
        raise Fail(what)


def wait_for(fn, timeout=10, what='condition', step=0.05):
    end = time.time() + timeout
    while True:
        v = fn()
        if v:
            return v
        if time.time() > end:
            raise Fail('timed out waiting for ' + what)
        time.sleep(step)


def run(prefix, setup=None, teardown=None, only=None):
    slow = '--slow' in sys.argv or os.environ.get('WEBTEST_SLOW') == '1'
    want = [a for a in sys.argv[1:] if not a.startswith('--')]
    fails = passes = skipped = 0
    ctx = None
    try:
        ctx = setup() if setup else None
    except Exception as e:
        print('FAIL %s :: set-up :: %s' % (prefix, ''.join(traceback.format_exception_only(type(e), e)).strip()))
        if teardown:
            try:
                teardown(ctx)
            except Exception:
                pass
        print('SUMMARY %s passes=0 fails=1 skipped=0' % prefix)
        return 1
    try:
        for name, fn, is_slow in _tests:
            if want and not any(w in name for w in want):
                continue
            if is_slow and not slow:
                skipped += 1
                print('SKIP %s :: %s (slow: run with --slow)' % (prefix, name))
                continue
            t = time.time()
            try:
                fn(ctx) if ctx is not None else fn()
                passes += 1
                print('PASS %s :: %s (%.1f s)' % (prefix, name, time.time() - t), flush=True)
            except Exception as e:
                fails += 1
                why = str(e) if isinstance(e, AssertionError) else ''.join(traceback.format_exception(type(e), e, e.__traceback__)[-3:]).strip().replace('\n', ' | ')
                print('FAIL %s :: %s :: %s (%.1f s)' % (prefix, name, why, time.time() - t), flush=True)
    finally:
        if teardown:
            teardown(ctx)
    print('SUMMARY %s passes=%d fails=%d skipped=%d' % (prefix, passes, fails, skipped), flush=True)
    return min(fails, 100)
