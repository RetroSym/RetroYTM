# Live check against the real servers (network): search, home, explore,
# album, playlist, next, player. python3 tests/live.py [query]
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE)); sys.path.insert(0, HERE)
import ytm, pcnet

def call(req):
    return pcnet.fetch(*req)

fails = []
def check(name, cond, info=''):
    print('%s %s %s' % (cond and 'PASS' or 'FAIL', name, info))
    if not cond: fails.append(name)

q = len(sys.argv) > 1 and sys.argv[1] or 'daft punk'
items, cont = ytm.parse_search(call(ytm.search_request(q)))
check('search songs', len(items) >= 5 and all(i['kind'] == 'song' for i in items), '%d items, cont=%s' % (len(items), bool(cont)))
for i in items[:3]: print('   ', i['title'], '|', i['sub'], '|', i['dur'], '|', i['artist'], '|', i['thumb'][:60])
if cont:
    more, c2 = ytm.parse_search(call(ytm.continuation_request('search', cont, ytm.MASK_SEARCH)))
    check('search continuation', len(more) >= 5, '%d items' % len(more))
for f in ('albums', 'artists', 'playlists', 'videos'):
    its, c = ytm.parse_search(call(ytm.search_request(q, f)))
    check('search ' + f, len(its) >= 1, '%d items, first %s %s %s' % (len(its), its and its[0]['kind'], its and its[0]['title'], its and its[0]['id']))
    if f == 'albums' and its: album = its[0]
    if f == 'artists' and its: artist = its[0]
    if f == 'playlists' and its: plist = its[0]
sh, cont = ytm.parse_feed(call(ytm.home_request()))
check('home', len(sh) >= 2, '%d shelves: %s' % (len(sh), ', '.join(['%s(%d,%s)' % (s['title'], len(s['items']), s['style']) for s in sh])))
sh, cont = ytm.parse_feed(call(ytm.explore_request()))
check('explore', len(sh) >= 2, '%d shelves: %s' % (len(sh), ', '.join(['%s(%d)' % (s['title'], len(s['items'])) for s in sh])))
for name, it in (('album', album), ('playlist', plist), ('artist', artist)):
    p = ytm.parse_browse(call(ytm.browse_request(it['id'])))
    n = sum([len(s['items']) for s in p['shelves']])
    check('browse ' + name, n >= 1 and p['title'], '%s | %s | plid=%s | %d shelves %d items | thumb=%s' % (p['title'], p['sub'], p['plid'], len(p['shelves']), n, p['thumb'][:50]))
pq = ytm.parse_next(call(ytm.next_request(None, plist['id'])))
check('next (playlist)', len(pq) >= 5, '%d songs, first %s' % (len(pq), pq and pq[0]['title']))
sh, c = ytm.parse_feed(call(ytm.browse_request('FEmusic_moods_and_genres')))
check('moods', len(sh) >= 1 and sh[0]['items'][0]['kind'] == 'mood', '%d shelves' % len(sh))
m = sh[0]['items'][0]
p = ytm.parse_browse(call(ytm.browse_request(m['id'], m['params'])))
check('mood page ' + m['title'], len(p['shelves']) >= 1, '%d shelves' % len(p['shelves']))
q2 = ytm.parse_next(call(ytm.next_request(items[0]['id'])))
check('next (radio)', len(q2) >= 10 and q2[0]['id'] == items[0]['id'], '%d songs, 2nd: %s - %s' % (len(q2), q2[1]['title'], q2[1]['sub']))
vis, ver = ytm.parse_session(call(ytm.session_request()))
check('visitor session', vis and ver, 'visitor %d chars, web version %s' % (len(vis), ver))
ytm.SESSION['visitor'] = vis
for c in ytm.DEFAULT_CLIENTS:
    p = ytm.parse_player(call(ytm.player_request(items[0]['id'], c)))
    print('    player', c['name'], items[0]['id'], p['status'], p['reason'], 'hls' if p['hls'] else '', p['itag'], p['length'], p['duration_ms'])
p = ytm.parse_player(call(ytm.player_request(items[0]['id'], ytm.DEFAULT_CLIENTS[0])))
check('player VISIONOS ' + items[0]['id'], p['status'] == 'OK' and p['hls'], '%s %s' % (p['status'], p['reason']))
print('%d failed' % len(fails))
sys.exit(len(fails) and 1 or 0)
