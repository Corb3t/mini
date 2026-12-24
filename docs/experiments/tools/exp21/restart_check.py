"""restart_check.py <reload-tokens.json> <ocr text>: passes only if the sprites counter restarted within 10 s of Command-R.

The frame is taken restartShotAt; a restarted page at 30 Hz cannot show more than 30.5 frames per second since reloadAt.
"""
import datetime as dt, json, math, re, sys

LIMIT_S = 10.0
RATE_MAX = 30.5


def check(record, ocr):
    if 'reloadAt' not in record or 'restartShotAt' not in record:
        return False, 'no restart frame recorded'
    t0 = dt.datetime.fromisoformat(record['reloadAt'].replace('Z', '+00:00'))
    t1 = dt.datetime.fromisoformat(record['restartShotAt'].replace('Z', '+00:00'))
    elapsed = (t1 - t0).total_seconds()
    if elapsed > LIMIT_S:
        return False, 'restart frame %.1f s after Command-R, over %.0f s' % (elapsed, LIMIT_S)
    m = re.search(r'n=25[0@oO]\s+frames=(\d+)', ocr)
    if not m:
        return False, 'counter unreadable or not n=250: %r' % ocr
    frames = int(m.group(1))
    ceiling = math.ceil(RATE_MAX * elapsed) + 1
    if frames > ceiling:
        return False, 'frames=%d at %.1f s, over %d: page did not restart' % (frames, elapsed, ceiling)
    return True, 'frames=%d at %.1f s after Command-R' % (frames, elapsed)


if __name__ == '__main__':
    ok, why = check(json.load(open(sys.argv[1])), sys.argv[2])
    print(('RESTART_OK ' if ok else 'RESTART_FAIL ') + why)
    sys.exit(0 if ok else 1)
