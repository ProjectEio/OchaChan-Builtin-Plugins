"""Reproducible packaging and dispatch samples, with no copyrighted game content."""
import zlib
from struct import pack


def xp3(compressed=False, continuation=False, protect=False, damage=False, name='scenario/first.ks'):
    header = b'XP3\r\n \n\x1a\x8bg\x01'
    data = b'\xff\xfe' + ('First[p]\nSecond[p]\n' + ';注释\n' * 200).encode('utf-16le')
    pieces = (data[:16], data[16:])
    base = 19 + (17 if continuation else 0)
    payload = b''
    segments = b''
    for i, raw in enumerate(pieces):
        method = compressed and i == 1
        body = zlib.compress(raw) if method else raw
        segments += pack('<IQQQ', method, base + len(payload), len(raw), len(body))
        payload += body
    if damage:
        payload = payload[:-1] + bytes([payload[-1] ^ 1])

    def chunk(tag, body):
        return tag + pack('<Q', len(body)) + body

    name = name.encode('utf-16le')
    info = pack('<IQQH', 0x80000000 if protect else 0, len(data), len(payload), len(name) // 2) + name
    table = chunk(b'File', chunk(b'info', info) + chunk(b'segm', segments) +
                  chunk(b'adlr', pack('<I', zlib.adler32(data))))
    prefix = pack('<Q', base + len(payload))
    if continuation:
        prefix = pack('<QBQ', 19, 128, 0) + prefix
    if compressed:
        packed = zlib.compress(table)
        index = pack('<BQQ', 1, len(packed), len(table)) + packed
    else:
        index = pack('<BQ', 0, len(table)) + table
    return header + prefix + payload + index


def archive_cases(root):
    tests = [
        ('raw', xp3(), True),
        ('zlib', xp3(compressed=True), True),
        ('continued', xp3(compressed=True, continuation=True), True),
        ('protected', xp3(protect=True), False),
        ('truncated', xp3(compressed=True)[:-1], False),
        ('damaged', xp3(compressed=True, damage=True), False),
        ('path', xp3(name='../first.ks'), False),
        ('cycle', xp3()[:11] + pack('<QBQQ', 19, 128, 0, 19), False),
    ]
    rows = []
    for key, payload, playable in tests:
        name = 'xp3-' + key
        path = root / name / 'data/export/data.xp3'
        path.parent.mkdir(parents=True)
        path.write_bytes(payload)
        rows.append((name, 'kirikiri' if playable else '-', 'export/data.xp3'))
    return rows


# Deliberately independent from the implementation's signature table.
EXPORTS = {
    'bitsy': ('Bitsy version 8 startExportedGame', ''),
    'monogatari': ('monogatari.min.js', 'js/script.js'),
    'twine': ('id="storearea" tiddler="Start"', ''),
    'renpy': ('renpy-web canvas', ''),
    'tyrano': ('tyrano_base', 'data/scenario/first.ks'),
    'webgal': ('WebGAL', 'game/scene/start.txt'),
    'tuesdayjs': ('tuesday.js', 'story.json'),
    'rpgmaker': ('js/rmmz_core.js', 'data/System.json'),
    'vnmaker': ('Visual Novel Maker', 'data/System.json'),
    'construct': ('scripts/main.js', 'scripts/c3runtime.js'),
    'ink': ('ink-full.js story.js', ''),
    'cocos2d': ('Cocos Creator', 'application.js'),
    'godot': ('GODOT_CONFIG new Engine(', ''),
    'unity': ('createUnityInstance( Build/game.loader.js', ''),
    'gamemaker': ('GameMaker html5game/', ''),
    'defold': ('dmloader.js Module.', ''),
    'pico8': ('pico8_buttons canvas', ''),
    'tic80': ('tic80.js canvas', ''),
    'gbstudio': ('GBStudio', 'rom/game.gb'),
    'love2d': ('love.js canvas', ''),
    'narrat': ('Narrat id="app"', ''),
}


def bundled_pages(root):
    # These verify dispatch and required assets only. They do not claim to be
    # working JS interpreters, WebAssembly applications or commercial games.
    wasm = b'\0asm\1\0\0\0'
    js = b'document.title = "local";'
    pages = {
        'unreal': ('Play.html', {
            'Play.html': b'<canvas></canvas><script src="Play.UE4.js"></script>',
            'Play.UE4.js': js, 'Play.data': b'content', 'Play.data.js': js,
            'Play.js': js, 'Play.wasm': wasm}),
        'pygame': ('index.html', {
            'index.html': b'<canvas></canvas><script src="python/pythons.js"># Pygbag\napk = "test.apk"</script>',
            'python/pythons.js': js, 'test.apk': b'PK\3\4game', 'python/python.wasm': wasm}),
        'flash': ('index.html', {
            'index.html': b'<script src="lib/ruffle.js"></script><embed src="demo.swf">',
            'lib/ruffle.js': js, 'lib/core.ruffle.test.js': js,
            'demo.swf': b'FWS\x08\x10\0\0\0' + bytes(8), 'lib/test.wasm': wasm}),
        'electron': ('src/game.html', {
            'package.json': b'{"main":"src/app.js","name":"demo","dependencies":{"electron":"*" }}',
            'src/app.js': b'let win=new BrowserWindow();win.loadFile(path.join(__dirname,"game.html"));',
            'src/game.html': b'<canvas></canvas><script src="./game.js"></script>', 'src/game.js': js}),
        'nwjs': ('pages/start.htm', {
            'package.json': b'{"name":"demo","main":"./pages/start.htm","devDependencies":{"nw":"*"}}',
            'pages/start.htm': b'<canvas></canvas><script src="./game.js"></script>', 'pages/game.js': js}),
    }
    for engine, (entry, files) in pages.items():
        for valid in (True, False):
            key = 'export-' + engine + ('' if valid else '-missing')
            for rel, data in files.items():
                if not valid and rel == next(reversed(files)):
                    continue
                path = root / key / 'data/demo' / rel
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
            # A truncated SWF is a matched native entry even with a complete
            # web loader. The mixed valid SWF case is exercised in player_launch.
            if engine == 'flash':
                yield key, '-', 'demo/demo.swf'
            else:
                yield key, engine if valid else '-', 'demo/' + entry


def web_cases(root):
    rows = []
    # A browser project can include an optional Electron development launcher.
    # The browser runtime must be a linked script, not just a comment or a file.
    for case in ('browser', 'missing-runtime', 'bad-script', 'desktop', 'explicit', 'broken-explicit'):
        name = 'wrapper-' + case
        data = root / name / 'data/book'
        (data / 'js').mkdir(parents=True)
        dep = 'dependencies' if case == 'desktop' else 'devDependencies'
        (data / 'package.json').write_text(
            '{"name":"test","main":"main.js","scripts":{"serve":"http-server ."},'
            '"' + dep + '":{"electron":"*"}}')
        main = {'explicit': 'loadFile("index.html")', 'broken-explicit': 'loadFile("missing.html")'}
        (data / 'main.js').write_text('new BrowserWindow().' + main.get(case, 'loadURL(remote)') + ';')
        (data / 'index.html').write_text(
            '<script src="./js/monogatari.js"></script><script src="js/script.js?v=2"></script>')
        if case != 'missing-runtime':
            (data / 'js/monogatari.js').write_text('window.monogatari={script:function(){}};')
        (data / 'js/script.js').write_bytes(
            b'\0' if case == 'bad-script' else b'monogatari.script({Start:[function(){return true;}]});')
        expected = {'browser': 'monogatari', 'explicit': 'electron'}.get(case, '-')
        rows.append((name, expected, 'book/index.html'))
    for engine, (markers, asset) in EXPORTS.items():
        for valid in (True, False):
            name = 'export-' + engine + ('' if valid else '-missing')
            data = root / name / 'data/book'
            data.mkdir(parents=True)
            page = 'play.html' if engine == 'monogatari' else 'index.html'
            (data / page).write_text(f'<!doctype html><!--{markers}-->'
                                             '<script src="./boot.js?v=1"></script>')
            if valid:
                (data / 'boot.js').write_text("document.title='loaded';")
            if asset:
                (data / asset).parent.mkdir(parents=True, exist_ok=True)
                (data / asset).write_bytes(b'\0')
            rows.append((name, engine if valid else '-', 'book/' + page))
    # Keep testing malformed native documents alongside a working web loader.
    for engine, marker in [('bitsy', '# BITSY VERSION 8 startExportedGame'),
                           ('twine', '<tw-storydata><tw-passagedata>'),
                           ('monogatari', 'monogatari.min.js')]:
        name = 'invalid-native-' + engine
        data = root / name / 'data/book'
        data.mkdir(parents=True)
        (data / 'index.html').write_text(f'<!doctype html><!--{marker}--><script src="boot.js"></script>')
        (data / 'boot.js').write_text("document.title='loaded';")
        if engine == 'monogatari':
            (data / 'js').mkdir()
            (data / 'js/script.js').write_bytes(b'\0')
        rows.append((name, '-', 'book/index.html'))
    rows.extend(bundled_pages(root))
    return rows
