# store: the local library (no account): liked songs, history, own
# playlists, the song cache index and settings, in one JSON file on the
# card. Python 2.5 compatible.
import os

import rjson

MAX_HISTORY = 100
KEEP = ('kind', 'id', 'title', 'sub', 'artist', 'dur', 'thumb', 'plid', 'path')


def slim(item):
    out = {}
    for k in KEEP:
        if k in item:
            out[k] = item[k]
    return out


class Store(object):
    def __init__(self, path):
        self.path = path
        self.data = {}
        try:
            f = open(path, 'rb')
            raw = f.read()
            f.close()
            self.data = rjson.loads(raw)
        except Exception:
            self.data = {}
        for k, v in (('likes', []), ('history', []), ('playlists', []),
                     ('cache', {}), ('settings', {})):
            if not isinstance(self.data.get(k), type(v)):
                self.data[k] = v
        self.dirty = 0

    def save(self):
        tmp = self.path + '.new'
        try:
            text = rjson.dumps(self.data)     # ASCII, no newlines
            f = open(tmp, 'w')
            try:
                f.write(text)
            finally:
                f.close()
            try:
                os.remove(self.path)
            except Exception:
                pass
            os.rename(tmp, self.path)
        except Exception:
            pass

    # likes
    def liked(self, vid):
        for it in self.data['likes']:
            if it.get('id') == vid:
                return 1
        return 0

    def toggle_like(self, item):
        likes = self.data['likes']
        for i in range(len(likes)):
            if likes[i].get('id') == item['id']:
                del likes[i]
                self.save()
                return 0
        likes.insert(0, slim(item))
        self.save()
        return 1

    # history
    def add_history(self, item):
        h = [it for it in self.data['history'] if it.get('id') != item.get('id')]
        h.insert(0, slim(item))
        self.data['history'] = h[:MAX_HISTORY]
        self.save()

    # playlists: [{'name': u'..', 'items': [...]}]
    def playlist_names(self):
        return [p['name'] for p in self.data['playlists']]

    def playlist(self, name):
        for p in self.data['playlists']:
            if p['name'] == name:
                return p
        return None

    def create_playlist(self, name):
        if self.playlist(name) is None:
            self.data['playlists'].append({'name': name, 'items': []})
            self.save()

    def add_to_playlist(self, name, item):
        p = self.playlist(name)
        if p is None:
            p = {'name': name, 'items': []}
            self.data['playlists'].append(p)
        if item.get('id') not in [it.get('id') for it in p['items']]:
            p['items'].append(slim(item))
        self.save()

    def remove_playlist(self, name):
        self.data['playlists'] = [p for p in self.data['playlists'] if p['name'] != name]
        self.save()

    def remove_from_playlist(self, name, vid):
        p = self.playlist(name)
        if p is not None:
            p['items'] = [it for it in p['items'] if it.get('id') != vid]
            self.save()

    def setting(self, key, default=None):
        return self.data['settings'].get(key, default)

    def set_setting(self, key, value):
        self.data['settings'][key] = value
        self.save()
