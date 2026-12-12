# Music on the phone, the download folder and ID3 tags (no network).
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

import localmusic
import translit
import net
import player
import store


def put(path, data):
    d = os.path.dirname(path)
    if not os.path.isdir(d):
        os.makedirs(d)
    f = open(path, 'wb')
    f.write(data)
    f.close()


class TestLocal(unittest.TestCase):
    def make(self):
        tmp = tempfile.mkdtemp()
        music = os.path.join(tmp, 'Music')
        tag = localmusic.to_bytes(localmusic.id3_header(u'Journey', u'Pradeep Kumar', u'Jaanu'))
        put(os.path.join(music, 'a.mp3'), tag + b'\xff\xfb' * 40)
        put(os.path.join(music, 'Daft Punk - Get Lucky.m4a'), b'x' * 50)
        put(os.path.join(music, 'Album', '03 - Plain.mp3'), b'\xff\xfb' * 10)
        put(os.path.join(music, 'notes.txt'), b'no')
        put(os.path.join(music, 'sys', 'hidden.mp3'), b'x')
        return tmp, music

    def test_scan_names_and_tags(self):
        tmp, music = self.make()
        items = localmusic.scan([music])
        names = [(i['title'], i['artist']) for i in items]
        self.assertEqual(len(items), 3)
        self.assertTrue((u'Journey', u'Pradeep Kumar') in names)
        self.assertTrue((u'Get Lucky', u'Daft Punk') in names)
        self.assertTrue((u'Plain', u'Album') in names)           # artist from the folder
        j = [i for i in items if i['title'] == u'Journey'][0]
        self.assertEqual(j['album'], u'Jaanu')
        self.assertTrue(localmusic.is_local(j['id']))
        # a second scan reuses the tags of unchanged files
        again = localmusic.scan([music], items, tags=lambda p: 1 / 0)
        self.assertEqual(len(again), 3)

    def test_play_local_and_history(self):
        tmp, music = self.make()
        item = [i for i in localmusic.scan([music]) if i['title'] == u'Journey'][0]
        st = store.Store(os.path.join(tmp, 'lib.json'))
        p = player.Player(net.Net(None, tmp), tmp, player.FakeSound(), st)
        p.play_queue([item])
        self.assertEqual(p.state, 'playing')
        self.assertEqual(p.sound.path, item['path'])
        self.assertEqual(p.download(item), 0)                    # nothing to save
        self.assertEqual(p.clear_cache(), 0)
        self.assertTrue(os.path.exists(item['path']))
        # the history keeps the path, so a later session can replay it
        self.assertEqual(st.data['history'][0]['path'], item['path'])

    def test_export_to_download_folder(self):
        tmp, music = self.make()
        st = store.Store(os.path.join(tmp, 'lib.json'))
        p = player.Player(net.Net(None, tmp), tmp, player.FakeSound(), st)
        out = os.path.join(tmp, 'Saved')
        p.export_dir = out
        item = {'kind': 'song', 'id': 'abcdefghijk', 'title': u'Song: One?', 'artist': u'Some Band'}
        p.downloads().insert(0, store.slim(item))
        src = p.song_path('abcdefghijk')
        put(src, b'AUDIO' * 100)
        p.cache['abcdefghijk'] = {'secs': 10, 'partial': 0, 't': 1}

        class D(object):
            vid = 'abcdefghijk'
            path = src
        p._export(D())
        dest = p.song_path('abcdefghijk')
        self.assertEqual(os.path.dirname(dest), out)
        self.assertTrue(dest.endswith('Some Band - Song One.aac'))
        f = open(dest, 'rb')
        raw = f.read()
        f.close()
        self.assertEqual(raw[:3], b'ID3')
        self.assertEqual(raw[-500:], b'AUDIO' * 100)
        self.assertFalse(os.path.exists(src))                     # moved, not copied
        self.assertTrue(p.saved('abcdefghijk'))
        p.remove_download('abcdefghijk')
        self.assertFalse(os.path.exists(dest))


class TestTranslit(unittest.TestCase):
    def test_scripts(self):
        r = translit.romanize
        self.assertEqual(r(u'\u0c24\u0c46\u0c32\u0c41\u0c17\u0c41'), u'telugu')
        self.assertEqual(r(u'\u0ba4\u0bae\u0bbf\u0bb4\u0bcd'), u'tamizh')
        self.assertEqual(r(u'Song \u0c28\u0c3e (feat.)'), u'Song naa (feat.)')
        hindi = u'\u0939\u093f\u0928\u094d\u0926\u0940'
        self.assertEqual(r(hindi), hindi)            # the phone draws Hindi itself
        self.assertEqual(r(u'plain text'), u'plain text')
        self.assertEqual(r(u''), u'')


if __name__ == '__main__':
    unittest.main()
