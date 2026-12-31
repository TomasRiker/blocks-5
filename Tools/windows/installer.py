"""installer.py - the setup on a real Windows: a new player goes through its
pages in English and a player of 1.1.2 in German and in the dark look, each
starts the game from the last page, which shows only the latter what is new,
and uninstalling leaves nothing but their saved games. The update removes what
1.1.2 alone needed, and one over 1.0.4 what that did, but not the player's own
files, which it kept in the same folder. In a folder with files of something
else the setup touches none of them.

    python installer.py SETUP STAGE MESA

SETUP is the setup built from Blocks5/setup, STAGE the folder it was made of
(Blocks5/stage) and MESA a folder with an opengl32.dll that draws in software,
which the started games get beside them. The old setups come from the author's
website, whose bytes are known.
"""

import hashlib
import io
import os
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.request
import winreg
import zipfile

import desktop as d

SETUP, STAGE, MESA = (os.path.abspath(p) for p in sys.argv[1:4])
OLD_SETUP = 'https://www.david-scherfgen.de/downloads/blocks-5-1.1.2-setup.exe'
OLD_SHA256 = '01b1f8f93bcff5afd52e324b2d8e9abab47270aae27751a356acb72e439c959e'
# The versions before that are in one archive, 215 MB of them.
OLDEST_SETUPS = 'https://www.david-scherfgen.de/downloads/blocks-5-historical-versions.zip'
OLDEST_SETUP = 'releases/blocks-5-1.0.4-setup.exe'
OLDEST_SHA256 = '9452648bd1c58322f50ef88d88e38a68ead3561da7375268e1eaecad3ff468d3'
KEY = r'Software\Microsoft\Windows\CurrentVersion\Uninstall\Blocks 5_is1'

DESKTOP_ICON = os.path.expanduser(r'~\Desktop\Blocks 5.lnk')


def installations():
    """What Windows lists as installed: where from, the folder, the version."""
    found = []
    for name, root, view in (('user', winreg.HKEY_CURRENT_USER, 0),
                             ('computer', winreg.HKEY_LOCAL_MACHINE, winreg.KEY_WOW64_32KEY),
                             ('computer, 64 bit', winreg.HKEY_LOCAL_MACHINE, winreg.KEY_WOW64_64KEY)):
        try:
            with winreg.OpenKey(root, KEY, 0, winreg.KEY_READ | view) as key:
                values = dict(winreg.EnumValue(key, i)[:2] for i in range(winreg.QueryInfoKey(key)[1]))
        except OSError:
            continue
        found.append({'for': name, 'folder': values.get('InstallLocation', '').rstrip('\\'),
                      'version': values.get('DisplayVersion', ''), 'uninstall': values.get('UninstallString', '').strip('"')})
    return found


def files(folder):
    return sorted(os.path.relpath(os.path.join(root, name), folder)
                  for root, _, names in os.walk(folder) for name in names)


def run(program, *arguments, seconds=300):
    log = os.path.join(d.OUT, '%s-%d.log' % (os.path.splitext(os.path.basename(program))[0], time.time()))
    code = subprocess.run([program] + list(arguments) + ['/LOG=' + log], timeout=seconds).returncode
    d.check(code == 0, '%s ends well' % os.path.basename(program), 'exit code %d, see %s' % (code, os.path.basename(log)))


def shortcuts():
    menus = [os.path.expandvars(p + r'\Microsoft\Windows\Start Menu\Programs\Blocks 5') for p in ('%APPDATA%', '%PROGRAMDATA%')]
    return [os.path.join(m, f) for m in menus if os.path.isdir(m) for f in os.listdir(m)]


def arguments(shortcut):
    """What a shortcut hands to the program it starts."""
    script = "(New-Object -ComObject WScript.Shell).CreateShortcut('%s').Arguments" % shortcut
    return subprocess.run(['powershell', '-NoProfile', '-Command', script], capture_output=True, text=True, timeout=60).stdout.strip()


def modes():
    """How the start menu's entries for the game start it."""
    return {os.path.basename(s)[:-4]: arguments(s) for s in shortcuts() if s.endswith(('mode).lnk', 'modus).lnk'))}


def matchesStage(folder):
    """Every file of the stage, byte for byte. The answer is what else lies there."""
    def read(*path):
        with open(os.path.join(*path), 'rb') as f: return f.read()
    wrong = [f for f in files(STAGE) if not os.path.isfile(os.path.join(folder, f)) or read(folder, f) != read(STAGE, f)]
    d.check(not wrong, 'all %d files are installed' % len(files(STAGE)), wrong)
    own = {f.lower() for f in files(STAGE)}
    return [f for f in files(folder) if f.lower() not in own and not f.lower().startswith('uninst')]


README_FOLDERS = ('levels', r'levels\campaigns', r'levels\skins', 'screenshots', 'videos')


def readmes(folder):
    """Its folders with a readme.txt that says what the player's are for."""
    return tuple(f for f in README_FOLDERS if os.path.isfile(os.path.join(folder, f, 'readme.txt')))


def uninstall(others=()):
    """With the files of something else that lie in the folder, if any."""
    for i in installations():
        d.software(i['folder'], None)
        run(i['uninstall'], '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART')
        # The uninstaller goes on from a copy of itself.
        d.check(d.waitFor(lambda: files(i['folder']) == list(others) and os.path.exists(i['folder']) == bool(others), 30),
                'only the other files are left' if others else 'the installation folder is gone', files(i['folder']))
    d.check(not installations(), 'nothing is listed as installed', installations())
    d.check(d.waitFor(lambda: not shortcuts(), 5), 'the start menu holds nothing of it', shortcuts())
    d.check(d.inHome('.initialized') == d.VERSION, 'the saved games stay')


# What the setup says, as far as it takes to find its way and to tell the
# languages apart.
SAYS = {
    'english': {
        'me': 'Install for me only (recommended)', 'next': ('Next', 'Install'), 'finish': 'Finish',
        'link': 'Legal notice and privacy policy', 'legal': 'Blocks 5: Legal Notice and Privacy Policy',
        'pages': ['Select Destination Location', 'Select Start Menu Folder', 'Select Additional Tasks',
                  'Ready to Install', 'Completing the Blocks 5 Setup Wizard']},
    'german': {
        'me': 'Installation nur f\xfcr Sie (empfohlen)', 'next': ('Weiter', 'Installieren'), 'finish': 'Fertigstellen',
        'link': 'Impressum und Datenschutz', 'legal': 'Blocks 5: Impressum und Datenschutz',
        'pages': ['Ziel-Ordner w\xe4hlen', 'Startmen\xfc-Ordner ausw\xe4hlen', 'Zus\xe4tzliche Aufgaben ausw\xe4hlen',
                  'Bereit zur Installation', 'Beenden des Blocks 5 Setup-Assistenten']}}


def wizard(language, dark=False, update=False):
    """Through the setup the way a player goes, with a picture of every page,
    up to the last one, which starts the game. An update asks neither for the
    folder nor for the start menu's."""
    says = SAYS[language]
    pages = says['pages'][2 if update else 0:]
    d.setting(winreg.HKEY_CURRENT_USER, r'Software\Microsoft\Windows\CurrentVersion\Themes\Personalize',
              'AppsUseLightTheme', 0 if dark else 1)
    process = subprocess.Popen([SETUP, '/LANG=' + language, '/LOG=' + os.path.join(d.OUT, 'wizard-%s.log' % language)])
    seen, last = [], []

    def nextPage():
        """The setup's window and the button to press, once there is a page
        that was not there before."""
        for window in d.windows():
            if window.kind not in ('TWizardForm', '#32770'): continue
            texts = [c.text.strip() for c in window.children() if c.visible]
            if texts == last: continue
            for caption in says['next'] + (says['me'], says['finish']):
                button = window.child(caption)
                if button: return window, button, texts
        return None

    while True:
        page = d.waitFor(nextPage, 60)
        if not page: break
        window, button, _ = page
        window.activate()
        time.sleep(0.7)
        last = [c.text.strip() for c in window.children() if c.visible]
        caption = button.text.replace('&', '')
        d.shoot('wizard-%s-%d' % (language, len(seen) + 1), window)
        if caption == says['me']:
            print('    the setup asks for whom to install')
        else:
            seen += [t.rstrip('.') for t in last if t.rstrip('.') in says['pages']] or [repr(last[:4])]
            link = [c for c in window.children() if c.visible and says['link'] in c.text]
            if d.check(link, '"%s" has the link to the legal page' % seen[-1], last) and len(seen) == 1:
                link[0].click()
                d.browser(says['legal'])
        if caption == says['finish']:
            for i in installations(): d.software(i['folder'], MESA)
        button.click()
        if caption == says['finish']: break
    d.check(seen == pages, 'the setup shows its pages in %s' % language, seen)
    try:
        d.check(process.wait(30) == 0, 'the setup ends well', process.returncode)
    except subprocess.TimeoutExpired:
        d.note('the setup goes on')


def started(name, updatedFrom=None):
    """The game that the setup's last page started. To a player of an older
    version it shows what is new, and only then, as to a new player at once,
    the offer of the CRT filter. A click reaches nothing but what is shown,
    and what it answers leaves its mark in the user directory."""
    game = d.waitWindow(60, kind='SDL_app')
    if not d.check(game, 'the game starts'):
        d.shoot(name + '-missing')
        print(d.log())
        for w in d.windows(): print('    window %r' % w, [c.text for c in w.children()][:4])
        return
    process = d.Process(game.process)

    def loaded():
        # It stands still behind another window.
        game.activate()
        return 'Loading sounds' in d.log() or not game.exists

    d.waitFor(loaded, 60)
    time.sleep(5)
    d.shoot(name)
    if not d.check('Loading sounds' in d.log() and game.exists, 'it loads'):
        print(d.log())
        game.close()
        process.ends()
        return
    # It hangs a row over the bottom while another program is in front.
    game.activate()
    d.check(d.waitFor(lambda: game.rect == (0, 0) + d.screenSize(), 5), 'it fills the screen', game.rect)
    d.check(not d.complaints(), 'its log has nothing to complain about', d.complaints())
    if updatedFrom:
        d.clickPicture(game, *d.CRT_NO_THANKS)
        d.check((d.inHome('.updated_from'), d.inHome('.crt_offered')) == (updatedFrom, None),
                'it shows what is new since %s first' % updatedFrom, (d.inHome('.updated_from'), d.inHome('.crt_offered')))
        d.clickPicture(game, *d.WHATS_NEW_OK)
        d.check(d.inHome('.updated_from') is None, 'until OK closes it', d.inHome('.updated_from'))
        d.shoot(name + '-crt')
    else:
        d.check(d.inHome('.updated_from') is None, 'nothing is new to this player', d.inHome('.updated_from'))
    d.clickPicture(game, *d.CRT_NO_THANKS)
    d.check(d.inHome('.crt_offered') == '1', 'it offers the CRT filter')
    quits(game, process)


def quits(game, process):
    """By Escape, which would only close a window that is still shown."""
    game.activate()
    d.press('Escape')
    code = process.ends()
    d.check(code == 0, 'then it shows nothing else, and Escape quits', code)
    if code is None: game.close()


def startedAgain(folder, name):
    os.remove(os.path.join(d.HOME, 'log.txt'))      # the first start's
    game = d.Game(os.path.join(folder, 'blocks5.exe'))
    window = game.waitWindow()
    if not d.check(window, 'it starts again'): return
    d.waitFor(lambda: window.activate() or 'Loading sounds' in d.log(), 60)
    time.sleep(5)
    d.shoot(name)
    quits(window, game)


def withoutIcon():
    """The shortcuts that Windows shows as a blank sheet, like a file of a
    kind it does not know."""
    unknown = os.path.join(d.OUT, 'file.unknown-kind')
    open(unknown, 'w').close()
    blank = d.iconOf(unknown)
    os.remove(unknown)
    return [os.path.basename(s) for s in shortcuts() if d.iconOf(s) == blank]


def shortcutNames(): return sorted(os.path.basename(s)[:-4] for s in shortcuts())


SHORTCUTS = {
    'english': ['Blocks 5 (fullscreen mode)', 'Blocks 5 (windowed mode)', 'Show readme file', 'Show user directory (screenshots, videos, levels)',
                'Uninstall Blocks 5', 'Visit Blocks 5 Website', 'Visit Scherfgen-Software Website'],
    'german': ['Benutzerverzeichnis anzeigen (Screenshots, Videos, Levels)', 'Blocks 5 (Fenstermodus)',
               'Blocks 5 (Vollbildmodus)', 'Blocks 5 deinstallieren', 'Blocks 5-Webseite besuchen', 'Readme-Datei anzeigen',
               'Scherfgen-Software-Webseite besuchen']}
# What the test and SDL put beside the game.
WRITTEN = set(d.SOFTWARE) | {'stdout.txt'}


def newPlayer():
    d.section('A new player')
    d.home()
    wizard('english')
    started('new-player')
    found = installations()
    if not d.check([(i['for'], i['version']) for i in found] == [('user', d.VERSION)], 'it is installed for this user', found): return
    besides = set(matchesStage(found[0]['folder'])) - WRITTEN
    d.check(not besides, 'and nothing else is', sorted(besides))
    d.check((readmes(d.HOME), readmes(found[0]['folder'])) == (README_FOLDERS, ()),
            "the player's folders have their readme.txt, the game's none", (readmes(d.HOME), readmes(found[0]['folder'])))
    d.check(shortcutNames() == SHORTCUTS['english'], 'the start menu has it', shortcutNames())
    d.check(not withoutIcon(), 'each shortcut with an icon', withoutIcon())
    # What SDL leaves there now and then, and a crash.
    for name in ('stdout.txt', 'stderr.txt'):
        with open(os.path.join(found[0]['folder'], name), 'w') as f: f.write('something')
    d.check(modes() == {'Blocks 5 (fullscreen mode)': '-fullscreen', 'Blocks 5 (windowed mode)': '-windowed'},
            'one entry for each mode', modes())
    uninstall()


def sharedFolder():
    d.section('A folder with files of something else in it')
    others = ['config.xml', 'zlib1.dll']        # names that 1.1.2 had as well
    folder = tempfile.mkdtemp()
    for name in others:
        with open(os.path.join(folder, name), 'w') as f: f.write('something else')
    # The second time over a game that is no older.
    for _ in range(2): run(SETUP, '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/DIR=' + folder, '/TASKS=')
    found = matchesStage(folder)
    d.check(found == others, 'the other files are still there', found)
    uninstall(others)


class Remote(io.RawIOBase):
    """A file on a web server, of which only what is read comes over."""
    def __init__(self, url):
        self.url, self.at = url, 0
        with urllib.request.urlopen(urllib.request.Request(url, method='HEAD')) as answer:
            self.size = int(answer.headers['Content-Length'])

    def seekable(self): return True

    def tell(self): return self.at

    def seek(self, offset, whence=0):
        self.at = offset + (0, self.at, self.size)[whence]
        return self.at

    def read(self, size=-1):
        end = min(self.size, self.at + size) if size is not None and size >= 0 else self.size
        if end <= self.at: return b''
        request = urllib.request.Request(self.url, headers={'Range': 'bytes=%d-%d' % (self.at, end - 1)})
        with urllib.request.urlopen(request) as answer: data = answer.read()
        self.at += len(data)
        return data


def oldSetup(data, sha256):
    """The path of an old version's setup, if it is the one that was released."""
    if not d.check(hashlib.sha256(data).hexdigest() == sha256, 'its setup is the one that was released'): return None
    path = os.path.join(d.OUT, 'old-setup.exe')
    with open(path, 'wb') as f: f.write(data)
    return path


def oldestPlayer():
    """Its exe says no version, and it has no user directory: what the player
    has made lies in the game's own folder."""
    d.section('A player of 1.0.4')
    with zipfile.ZipFile(Remote(OLDEST_SETUPS)) as setups: data = setups.read(OLDEST_SETUP)
    old = oldSetup(data, OLDEST_SHA256)
    if not old: return
    run(old, '/LANG=german', '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/TASKS=')
    os.remove(old)
    before = installations()
    print('    ', before, shortcutNames())
    folder = before[0]['folder']
    print('     its folder has:', files(folder))
    own = ['progress.zip', r'screenshots\picture.png']
    for name in own:
        with open(os.path.join(folder, name), 'w') as f: f.write('something')

    run(SETUP, '/LANG=english', '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/TASKS=')
    now = installations()
    d.check([(i['for'], i['folder'], i['version']) for i in now] == [(before[0]['for'], folder, d.VERSION)],
            'the update goes where 1.0.4 was, and only there', now)
    left = matchesStage(folder)
    d.check(left == own, "only the player's own files are left of it", left)
    d.check(not os.path.exists(os.path.join(folder, 'videos')), 'and no empty folder')
    d.check(shortcutNames() == SHORTCUTS['english'], 'nor a shortcut of it', shortcutNames())
    uninstall(own)
    # 1.1.2 goes into the same folder next, and with a progress.zip there it
    # would ask a question at its first start.
    shutil.rmtree(folder)


def oldPlayer():
    d.section('A player of 1.1.2')
    with urllib.request.urlopen(OLD_SETUP) as answer: data = answer.read()
    old = oldSetup(data, OLD_SHA256)
    if not old: return
    # A setup names its shortcuts in its language, and the update comes in one
    # of the two. The second time with everything it offers.
    for language, tasks in (('english', ''),
                            ('german', 'InstallVC2013Runtime,InstallOpenAL11,EnableUpdateChecker,CreateDesktopIcon,ShowReadme')):
        run(old, '/LANG=' + language, '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/TASKS=' + tasks)
    os.remove(old)
    d.home()
    before = installations()
    print('    ', shortcutNames())
    folder = before[0]['folder']
    # It opens its readme in Notepad, which on Windows 11 can take so long to
    # come up that it reads the file just when the update wants to delete it.
    readme = os.path.join(folder, 'readme.txt')
    notepad = d.waitFor(lambda: [w for w in d.windows() if w.title.startswith('readme')], 30) or []
    print('    its readme is open in', notepad)
    for w in notepad: w.close()
    d.check(d.waitFor(lambda: not d.held(readme), 30), 'its readme is closed again')
    d.software(folder, MESA)
    # Without a sound device 1.1.2 ends at once, but not before it has laid
    # out the user directory.
    # In between it asks the website for a newer version, and with this one out
    # it offers that and waits for an answer. A box of Yes and No has no other
    # way to be closed than one of the two.
    game = subprocess.Popen([os.path.join(folder, 'blocks5.exe'), '-windowed'], cwd=folder)
    offer = d.waitFor(lambda: game.poll() is not None or d.findWindow(title='Update available!', process=game.pid), 60)
    if isinstance(offer, d.Window):
        print('    it offers an update')
        no = d.waitFor(lambda: offer.child('No'), 10)
        if no: no.click()
    try: game.wait(60)
    except subprocess.TimeoutExpired:
        d.shoot('old-game-stays')
        d.note('1.1.2 does not end, its windows: %s' % [w for w in d.windows() if w.process == game.pid])
        game.kill()
    d.check(d.inHome('.initialized') == '1.1.2', '1.1.2 has laid out the user directory', files(d.HOME))
    print('    .update_checker says %r' % d.inHome('.update_checker'))

    wizard('german', dark=True, update=True)
    started('old-player', '1.1.2')
    startedAgain(folder, 'old-player-again')
    now = installations()
    d.check([(i['for'], i['folder'], i['version']) for i in now] == [(before[0]['for'], folder, d.VERSION)],
            'it is installed where 1.1.2 was, and only there', now)
    left = set(matchesStage(folder)) - WRITTEN
    d.check(not left, 'no other file of 1.1.2 is left', sorted(left))
    empty = [f for f in ('screenshots', 'videos') if os.path.exists(os.path.join(folder, f))]
    d.check(not empty, 'nor an empty folder', empty)
    d.check(shortcutNames() == SHORTCUTS['german'], 'nor a shortcut of it', shortcutNames())
    d.check(not withoutIcon(), 'and each has an icon', withoutIcon())
    print('    the user directory has:', files(d.HOME))
    d.check(d.inHome('.initialized') == d.VERSION, 'the user directory is updated')
    d.check(set(modes().values()) == {'-fullscreen', '-windowed'}, 'one entry for each mode', modes())
    d.check(os.path.isfile(DESKTOP_ICON) and arguments(DESKTOP_ICON) == '-fullscreen', 'the desktop icon starts it in fullscreen')
    left = [f for f in files(d.HOME) if 'update_checker_' in f or f.endswith('blocks.zip')]
    d.check(not left, 'the switches and the copies of shipped files are gone from there too', left)
    uninstall()
    d.check(not os.path.exists(DESKTOP_ICON), 'the desktop icon is gone')


if __name__ == '__main__':
    d.prepare()
    newPlayer()
    sharedFolder()
    oldestPlayer()
    oldPlayer()
    d.finish()
