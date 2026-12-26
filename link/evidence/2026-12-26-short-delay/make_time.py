# make_time.py OLD NEW: what computing a packet's I/Q takes, with the link programs (and their wifi_tx.so) in two folders. By turns, 5 rounds of 200 packets each; median and 99 % in us.
import json, os, statistics as st, subprocess, sys, time
if sys.argv[1] == '--one':
    sys.path.insert(0, sys.argv[2]); import formats; R = {}
    for rate, ex, m in ((7.53e6, False, 'qam34'), (16e6 / 3, True, 'qam34'), (16e6 / 3, True, 'qam12')):
        w = formats.Wifi5(rate, ex)
        for n in (88, 1432):
            d = os.urandom(n); v = []
            for i in range(220): a = time.perf_counter(); w.modulate(d, 1 + i, m); v.append((time.perf_counter() - a) * 1e6); time.sleep(.0005)
            R[f'{m} at {rate / 1e6:.2f} MS/s, {n} bytes'] = v[20:]
    print(json.dumps(R)); sys.exit()
A = {}
for r in range(5):
    for k, p in (('before', sys.argv[1]), ('now', sys.argv[2])):
        for q, v in json.loads(subprocess.run([sys.executable, __file__, '--one', p], capture_output=True, text=True, check=True, env=os.environ).stdout.splitlines()[-1]).items(): A.setdefault(q, {}).setdefault(k, []).append(v)
for q, x in A.items():
    print(f'{q:36}', '   '.join(f"{k} {st.median(sum(v, [])):5.0f} (rounds {min(map(st.median, v)):.0f} to {max(map(st.median, v)):.0f}; 99 % {sorted(sum(v, []))[989]:.0f})" for k, v in x.items()))
