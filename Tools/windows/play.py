"""play.py - the game on a real Windows, one part of the tests at a time.

    python play.py start  GAMEFOLDER --mesa FOLDER
    python play.py menu   GAMEFOLDER --mesa FOLDER --hooks EXE
    python play.py levels GAMEFOLDER --mesa FOLDER --hooks EXE

start   the game as it ships: without a folder for its saved games, without a
        graphics driver, crashing, and started for the first time, in the
        fullscreen
menu    the update check, the legal page, and file names with umlauts through
        Windows' own dialogs, under its UTF-8 code page as well
levels  the recordings of 1.1.2 (LinuxBuild/test/logic) and every level of the
        campaign, a picture of each

GAMEFOLDER is a folder as Blocks5/stage.bat fills it, --mesa one with an
opengl32.dll that draws in software, and --hooks blocks5.exe compiled with
BLOCKS5_TEST_HOOKS, release or debug.
"""

import argparse
import ctypes
import glob
import http.server
import os
import shutil
import sys
import threading
import time
import winreg

import desktop as d

parser = argparse.ArgumentParser()
parser.add_argument('part', choices=('start', 'menu', 'levels'))
parser.add_argument('folder')
parser.add_argument('--mesa', required=True)
parser.add_argument('--hooks')
options = parser.parse_args()
FOLDER = os.path.abspath(options.folder)
EXE = os.path.join(FOLDER, 'blocks5.exe')
LEVELS = os.path.join(d.ROOT, 'Blocks5', 'levels')
LOGIC = os.path.join(d.ROOT, 'LinuxBuild', 'test', 'logic')
if options.hooks:
    # Next to the game's files, where Windows looks for the DLLs.
    HOOKS = os.path.join(FOLDER, 'hooks.exe')
    shutil.copy(options.hooks, HOOKS)


def opened(game):
    if d.check(game.waitWindow(), "the game's window comes up", game.process.poll()): return game
    d.shoot('no-window')
    for w in d.windows(): print('    window %r' % w, [c.text for c in w.children()][:4])
    print(d.log())
    raise d.GameStopped(game)


def hooked(*arguments, exe=None, **more):
    """A build with hooks, in its main menu."""
    game = opened(d.Game(exe or HOOKS, '-windowed', '-nosplash', *arguments, hooks=True, folder=FOLDER, **more))
    if not game.waitState('GS_Menu', 120): raise d.GameStopped(game)
    game.window.activate()
    return game


def quits(game):
    d.check(game.window.close() and game.ends() == 0, 'the game quits', game.process.poll())
    d.check(not d.complaints(), 'its log has nothing to complain about', d.complaints())


# --- start -----------------------------------------------------------------

def report(game, name, message, german=False, logged=True):
    """The window the game gives up with."""
    title, copy, close = (('Blocks 5 funktioniert nicht richtig', 'Text kopieren', 'Schlie\xdfen') if german else
                          ("Blocks 5 doesn't work correctly", 'Copy text', 'Close'))
    window = d.waitWindow(40, title=title)
    if not d.check(window, 'the window with the mail to the author comes up'):
        d.shoot(name + '-missing')
        for w in d.windows(): print('    window %r' % w)
        game.stop()
        return
    time.sleep(1)
    d.shoot(name, window)
    text = max((c.text for c in window.children()), key=len)
    d.check(message in text, 'it says "%s"' % message, text[:300])
    if logged: d.check('Installed game version: ' + d.VERSION in text, 'the log is in it', text[:300])
    window.child(copy).click()
    # Windows' clipboard history opens it as well, right after the game.
    d.waitFor(lambda: d.clipboard() == text, 5)
    copied = d.clipboard()
    d.check(copied == text, '"%s" copies all of it' % copy, '%d characters of %d' % (len(copied or ''), len(text)))
    window.child(close).click()
    d.check(d.waitFor(lambda: not window.exists, 5), '"%s" closes it' % close)
    code = game.ends()
    d.check(code == 1, 'the game ends with 1', code)


def withoutFolder():
    d.section('No folder for the saved games')
    d.home()
    with open(d.HOME, 'w') as f: f.write('a file where the folder should be')
    report(d.Game(EXE), 'no-folder', 'Blocks 5 could not create the folder for its saved games and settings.', logged=False)
    os.remove(d.HOME)


def withoutDriver():
    d.section('Without a graphics driver')
    d.home()
    d.software(FOLDER, None)
    report(d.Game(EXE), 'no-driver', 'needs a graphics driver with OpenGL 2.0')


def crash():
    d.section('A crash')
    d.home(d.VERSION)
    report(d.Game(EXE, '-windowed', '-simulatecrash'), 'crash', 'An exception was thrown!')

    d.section('An error, in German')
    d.home(d.VERSION, [('config.xml', '<?xml version="1.0" ?>\n<Config><Language>de</Language></Config>\n')])
    report(d.Game(EXE, '-windowed', '-simulateerror'), 'german', 'funktioniert auf meinem Computer nicht richtig', german=True)


def firstStart():
    d.section('The first start, in the fullscreen')
    d.home()
    game = opened(d.Game(EXE))
    screen = (0, 0) + d.screenSize()

    def loaded():
        # It stands still behind another window.
        game.window.activate()
        return 'Loading sounds' in d.log()

    d.check(d.waitFor(loaded, 60), 'it loads')
    time.sleep(6)
    # It hangs a row over the bottom while another program is in front.
    game.window.activate()
    d.check(d.waitFor(lambda: game.window.rect == screen, 5), 'it fills the screen', game.window.rect)
    d.check(d.colours(d.shoot('first-start')) > 1000, 'and shows something')

    d.clickPicture(game.window, *d.CRT_NO_THANKS)
    d.shoot('menu')
    game.press('F11')
    pictures = [f for f in os.listdir(os.path.join(d.HOME, 'screenshots')) if f != 'readme.txt']
    if d.check(len(pictures) == 1, 'F11 takes a screenshot', pictures):
        shutil.copy(os.path.join(d.HOME, 'screenshots', pictures[0]), os.path.join(d.OUT, 'F11-' + pictures[0]))
    game.press('F12', rest=4)
    game.press('F12', rest=3)
    videos = [f for f in os.listdir(os.path.join(d.HOME, 'videos')) if f != 'readme.txt']
    if d.check(len(videos) == 1, 'F12 makes a video', videos):
        video = os.path.join(d.HOME, 'videos', videos[0])
        d.check(os.path.getsize(video) > 100000, 'with something in it', os.path.getsize(video))
        shutil.copy(video, os.path.join(d.OUT, 'F12-' + videos[0]))

    game.press('Alt+Return', rest=3)
    d.check(game.window.client[2:] == (640, 480), 'Alt+Return puts it into a window', game.window.rect)
    d.shoot('windowed')
    game.press('Alt+Return', rest=3)
    d.check(game.window.rect == screen, 'and back', game.window.rect)
    d.shoot('fullscreen-again')

    d.clickPicture(game.window, 572, 472)       # Legal Notice & Privacy
    d.browser('Blocks 5: Legal Notice and Privacy Policy')
    game.window.activate()
    time.sleep(2)
    d.shoot('back-in-the-game')
    game.press('Escape')
    code = game.ends(15)
    d.check(code == 0, 'Escape quits', code)
    d.shoot('quit')
    d.check(d.inHome('.initialized') == d.VERSION and d.inHome('config.xml'), 'the settings are saved', os.listdir(d.HOME))
    d.check(not d.complaints(), 'its log has nothing to complain about', d.complaints())


# --- menu ------------------------------------------------------------------

class Website(http.server.BaseHTTPRequestHandler):
    """What stands in for the website: whatever a step wants it to say."""
    status, version, asked = 200, '', []

    def do_GET(self):
        Website.asked.append(self.headers.get('User-Agent'))
        self.send_response(Website.status)
        self.send_header('Content-Length', str(len(Website.version)))
        self.end_headers()
        self.wfile.write(Website.version.encode())

    def log_message(self, *_): pass


AGENT = 'Scherfgen-Software Blocks 5 (%s; Windows)' % d.VERSION


def updateCheck():
    d.section('The update check')
    server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Website)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    d.home('1.1.2', [('.update_checker', '1')])
    game = d.Game(HOOKS, '-windowed', '-nosplash', hooks=True, folder=FOLDER,
                  environment={'B5_UPDATE_URL': 'http://127.0.0.1:%d/version.txt' % server.server_address[1]})
    opened(game)
    if not game.waitState('GS_Menu'): raise d.GameStopped(game)
    text = game.element('WhatsNewPane.WhatsNew.Text')
    d.check(text['shown'] and text['value'].startswith('Version ' + d.VERSION), 'a player of 1.1.2 sees what is new', text)
    d.shoot('whatsnew')
    game.click('WhatsNewPane.WhatsNew.OK')
    toast = d.waitFor(lambda: [t for t in game.look()['toasts'] if 'UPDATE_CHECK_NOW_OFF' in t], 5)
    d.check(toast, 'and told that the check at every start is off now', game.tree['toasts'])
    d.check(d.inHome('.update_checker') is None, 'the old switch is gone')
    d.check(not Website.asked, 'nothing has asked the website', Website.asked)
    game.window.activate()

    def button(): return game.element('Menu.VersionButton')['title'].split('\xb6')

    for status, version, says in ((200, d.VERSION, 'Up to date'), (404, 'no such page', 'ERROR!'), (200, '99.0.0', 'UPDATE!')):
        Website.status, Website.version = status, version
        game.click('Menu.VersionButton')
        d.check(d.waitFor(lambda: button() == ['v' + d.VERSION, says], 15), 'the website says %s: %s' % (version, says), button())
    d.check(len(Website.asked) == 3 and all(a == AGENT for a in Website.asked), 'it was asked by this version for Windows', Website.asked)
    d.shoot('update')
    print('\n'.join('    ' + l for l in d.log().splitlines() if 'pdate' in l))
    game.click('Menu.Options')
    d.check(game.element('OptionsPane.Options.UpdateCheck')['checked'] is False, 'the box in the options is clear')
    d.shoot('options')
    game.click('OptionsPane.Options.Privacy')
    d.browser('Blocks 5: Legal Notice and Privacy Policy')
    game.click('OptionsPane.Options.Cancel')
    quits(game)

    # The server speaks no TLS, so the first try fails as it does on a Windows
    # whose encryption is too old for the website.
    d.home(d.VERSION)
    Website.asked.clear()
    address = '://127.0.0.1:%d/version.txt' % server.server_address[1]
    game = hooked(environment={'B5_UPDATE_URL': 'https' + address, 'B5_UPDATE_HTTP_URL': 'http' + address})
    game.click('Menu.VersionButton')
    d.check(d.waitFor(lambda: button() == ['v' + d.VERSION, 'UPDATE!'], 30), 'without HTTPS it asks over HTTP', button())
    d.check(Website.asked == [AGENT], 'once', Website.asked)
    print('\n'.join('    ' + l for l in d.log().splitlines() if 'pdate' in l))
    server.shutdown()
    quits(game)

    d.home(d.VERSION)
    game = hooked('-updatecheckversion', '1.0.0', environment={'B5_UPDATE_URL': ''})
    game.click('Menu.VersionButton')
    if d.check(d.waitFor(lambda: button() == ['v1.0.0', 'UPDATE!'], 20), 'the real website offers 1.0.0 an update', button()):
        print('    %r' % game.element('Menu.VersionButton').get('toolTip'))
        game.click('Menu.VersionButton')
        d.browser('Blocks 5 | David Scherfgen')
    print('\n'.join('    ' + l for l in d.log().splitlines() if 'pdate' in l))
    quits(game)


def utf8(exe):
    """A copy of the game for which Windows' code page is UTF-8, as its region
    settings make it for every program. A manifest does it for one."""
    copy = exe[:-4] + '-utf8.exe'
    shutil.copy(exe, copy)
    manifest = b'''<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0"><application xmlns="urn:schemas-microsoft-com:asm.v3">
<windowsSettings><activeCodePage xmlns="http://schemas.microsoft.com/SMI/2019/WindowsSettings">UTF-8</activeCodePage></windowsSettings>
</application></assembly>'''
    k = d.kernel32
    k.BeginUpdateResourceW.restype = ctypes.c_void_p
    k.UpdateResourceW.argtypes = [ctypes.c_void_p] * 3 + [ctypes.c_ushort, ctypes.c_char_p, ctypes.c_ulong]
    k.EndUpdateResourceW.argtypes = [ctypes.c_void_p, ctypes.c_int]
    update = k.BeginUpdateResourceW(copy, False)
    # RT_MANIFEST 1, in the language the linker wrote it in, American English
    if not k.UpdateResourceW(update, 24, 1, 0x409, manifest, len(manifest)) or not k.EndUpdateResourceW(update, False):
        d.note('no manifest for %s: error %d' % (copy, ctypes.get_last_error()))
    return copy


def names():
    """Umlauts in the user's folder, in a level's name and on the way through
    the Manager's dialogs."""
    blocks = os.path.join(os.path.dirname(d.HOME), 'Bl\xf6cke')
    d.setting(winreg.HKEY_CURRENT_USER, r'Software\Microsoft\Windows\CurrentVersion\Explorer\User Shell Folders',
              'Personal', blocks)
    d.HOME = os.path.join(blocks, 'Blocks 5')
    away = os.path.join(d.OUT, '\xdcber')
    os.makedirs(away, exist_ok=True)
    with open(os.path.join(LEVELS, 'example01.xml'), 'rb') as f: level = f.read()

    def dialog(path):
        """Windows' own dialog for a file. The answer is the name it offered."""
        window = d.waitWindow(20, process=game.process.pid, kind='#32770')
        if not d.check(window, 'a dialog comes up'): return None
        time.sleep(1.5)
        field = [c for c in window.children() if c.visible and c.kind == 'Edit'][0]
        offered = field.text
        d.shoot('dialog-%d' % len(glob.glob(os.path.join(d.OUT, 'dialog-*'))), window)
        field.click()
        d.press('Ctrl+A', rest=0.2)
        d.typeText(path)
        d.press('Return')
        d.waitFor(lambda: not window.exists, 10)
        return offered

    def content(*path):
        path = os.path.join(*path)
        if not os.path.exists(path): return None
        with open(path, 'rb') as f: return f.read()

    for exe, codePage in ((HOOKS, 'its own'), (utf8(HOOKS), 'UTF-8')):
        d.section('File names, the code page being %s' % codePage)
        d.home(d.VERSION)
        with open(os.path.join(d.HOME, 'levels', 'B\xe4r.xml'), 'wb') as f: f.write(level)
        for name in ('B\xf6r.xml', 'B\xe4r2.xml'):
            if os.path.exists(os.path.join(away, name)): os.remove(os.path.join(away, name))
        with open(os.path.join(away, 'B\xf6r.xml'), 'wb') as f: f.write(level)
        game = hooked(exe=exe)
        game.click('Menu.Manager')
        items = 'Menu.ManagerPane.Manager.Items'
        d.check(game.element(items)['selectedText'] == 'B\xe4r.xml', 'the level is listed by its name', game.elements[items])
        game.click('Menu.ManagerPane.Manager.Export')
        offered = dialog(os.path.join(away, 'B\xe4r2.xml'))
        # Explorer's setting decides whether the dialog shows the .xml.
        d.check(offered in ('B\xe4r', 'B\xe4r.xml'), 'the export offers its name', offered)
        d.check(d.waitFor(lambda: content(away, 'B\xe4r2.xml') == level, 5), 'and writes the level where the dialog says', os.listdir(away))
        game.window.activate()
        game.click('Menu.ManagerPane.Manager.Import')
        dialog(os.path.join(away, 'B\xf6r.xml'))
        d.check(d.waitFor(lambda: content(d.HOME, 'levels', 'B_r.xml') == level, 5), 'the import reads one from there',
                os.listdir(os.path.join(d.HOME, 'levels')))
        d.shoot('manager')
        game.press('Escape')

        # The level editor, with no name in its box yet, offers the levels.
        saved = os.path.join(d.HOME, 'levels', 'B\xe4r.xml')
        os.utime(saved, (0, 0))
        game.click('Menu.LevelEditor')
        game.waitState('GS_LevelEditor')
        game.click('LevelEditor.ShowMenu')
        game.click('LevelEditor.MenuPane.Menu.Load')
        found = []
        for row in range(game.element('LevelEditor.SearchPane.Search.Files')['items']):
            game.click('LevelEditor.SearchPane.Search.Files', row=row)
            found.append(game.element('LevelEditor.SearchPane.Search.Files')['selectedText'])
            if found[-1].startswith('B\xe4r'): break
        d.check(found and found[-1].startswith('B\xe4r'), 'the level editor lists the level', found)
        game.click('LevelEditor.SearchPane.Search.Select')
        game.press('Ctrl+S')
        d.shoot('editor')
        d.check(os.path.getmtime(saved) > 1e9, 'and saves it where it was')
        d.check(sorted(os.listdir(os.path.dirname(saved))) == ['B_r.xml', 'B\xe4r.xml', 'campaigns', 'skins'],
                'under no other name', os.listdir(os.path.dirname(saved)))
        quits(game)
        d.check(d.inHome('config.xml') and os.listdir(blocks) == ['Blocks 5'], 'everything stays in the one folder', os.listdir(blocks))


# --- levels ----------------------------------------------------------------

def logic():
    d.section('The logic of 1.1.2')
    d.home(d.VERSION)
    game = hooked()
    # The demo's level goes on otherwise, and draws from the same generator.
    game.ask('freeze 0')
    for record in sorted(glob.glob(os.path.join(LOGIC, '*.txt'))):
        name = os.path.basename(record)
        with open(record) as f: wanted = f.read()
        ticks = wanted.rstrip().rsplit('\n', 1)[-1].split(':')[0]
        started = time.monotonic()
        played = game.ask('logic %s %s' % (ticks, record[:-4].replace('\\', '/') + '.xml'), 180)
        if d.check(played == wanted, '%s runs as in 1.1.2 (%.1f s)' % (name[:-4], time.monotonic() - started)): continue
        with open(os.path.join(d.OUT, 'played-' + name), 'w') as f: f.write(played or 'no answer')
        if not game.running: raise d.GameStopped(game)
    quits(game)


def levels():
    d.section('All levels of the campaign')
    d.home(d.VERSION)
    count = len(glob.glob(os.path.join(LEVELS, 'level_*.xml')))
    game = hooked()
    game.click('Menu.StartGame')
    if not game.waitState('GS_SelectLevel', 60): raise d.GameStopped(game)
    game.press('Ctrl+Shift+F7')        # opens every level
    game.press('Home')
    played = 0
    for number in range(1, count + 1):
        if not game.click('SelectLevel.PlayLevel') or not game.reaches('GS_Game', 60): break
        time.sleep(1)
        with open(game.frame('level-%02d' % number), 'rb') as f: picture = f.read()
        if len(picture) < 10000: d.note('level %d shows hardly anything' % number)
        game.press('Escape', rest=0.5)
        if not game.click('Game.MenuPane.Menu.Quit') or not game.reaches('GS_SelectLevel', 60): break
        played += 1
        if number < count: game.click('SelectLevel.NextLevel', 0.3)
    d.check(played == count, 'all %d open and close' % count, 'only %d' % played)
    d.check(len(set(open(f, 'rb').read() for f in glob.glob(os.path.join(d.OUT, 'level-*.png')))) == count, 'no two look the same')
    quits(game)


PARTS = {'start': (withoutFolder, withoutDriver, lambda: d.software(FOLDER, options.mesa), crash, firstStart),
         'menu': (updateCheck, names),
         'levels': (logic, levels)}
d.prepare()
if options.part != 'start': d.software(FOLDER, options.mesa)
for part in PARTS[options.part]:
    try:
        part()
    except d.GameStopped as e:
        d.note(str(e))
        d.shoot('stopped')
        print('\n'.join('    ' + l for l in d.log().splitlines()[-40:]))
        for w in d.windows(): print('    window %r' % w, [c.text for c in w.children()][:4])
        e.game.stop()
d.finish()
