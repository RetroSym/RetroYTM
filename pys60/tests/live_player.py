# Live: Net + Player + Download against the real servers with the PC
# stand-in for retrotls. python3 tests/live_player.py [videoId]
import os, sys, time, tempfile
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE)); sys.path.insert(0, HERE)
import fake_retrotls, net, player, store, ytm

tmp = tempfile.mkdtemp(prefix='retroytm')
logs = []
n = net.Net(fake_retrotls, tmp, log=logs.append)
st = store.Store(os.path.join(tmp, 'lib.json'))
snd = player.FakeSound()
p = player.Player(n, tmp, snd, st, log=logs.append)
vid = len(sys.argv) > 1 and sys.argv[1] or 'dQw4w9WgXcQ'
p.play_queue([{'kind': 'song', 'id': vid, 'title': u'test', 'dur': u'3:33'}])
t0 = time.time()
started = None
while time.time() - t0 < 300:
    n.tick(); p.tick()
    if p.state == 'playing' and started is None:
        started = time.time() - t0
    if p.dl and p.dl.state in ('done', 'error'):
        break
    time.sleep(0.05)
d = p.dl
print('state %s dl %s mode %s client %s partial %s error %r' % (p.state, d.state, d.mode, d.client and d.client['name'], d.partial, d.error))
print('segments %d, converted %.1f of %.1f s' % (len(d.segs), d.seconds(), d.total_seconds()))
print('bytes %d of %d, converted %.1f s, started playing after %s s' % (d.pos, d.length, d.seconds(), started and '%.1f' % started))
print('requests: %d, hosts: %s' % (len(fake_retrotls.calls), sorted(set([c[0].split('/')[2] for c in fake_retrotls.calls]))))
for l in logs[-5:]: print('log:', l[:200])
sz = os.path.getsize(p.song_path(vid))
print('aac file %d bytes' % sz)
os.system('ffprobe -v error -show_entries format=duration -of csv=p=0 %s' % p.song_path(vid))
ok = (d.state == 'done' and sz > 100000 and p.state == 'playing' and not d.partial
      and d.seconds() >= 0.95 * d.total_seconds())
print(ok and 'PASS' or 'FAIL')
sys.exit(not ok)
