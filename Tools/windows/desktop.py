"""desktop.py - Windows' desktop for the tests beside this file: windows and
what stands in them, pictures of the screen, the mouse and the keys, the game
and its test hooks. Nothing but Python's own library, since the machines the
tests run on are new every time.

The keys and the mouse are real input, sent through SendInput, so they take
the way a player's take. That needs the desktop to itself, and the tests write
over the player's own Documents\\Blocks 5 and install and uninstall the game:
they belong on a machine that is thrown away afterwards, and start nowhere
else.
"""

import ctypes
import glob
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time
import winreg
import zlib
from ctypes import wintypes

if os.environ.get('GITHUB_ACTIONS') != 'true' and os.environ.get('B5_THROWAWAY') != '1':
    sys.exit('This installs, uninstalls and deletes the saved games of Blocks 5.\n'
             'Set B5_THROWAWAY=1 on a machine where that does no harm.')

user32 = ctypes.WinDLL('user32', use_last_error=True)
gdi32 = ctypes.WinDLL('gdi32', use_last_error=True)
kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
shell32 = ctypes.WinDLL('shell32', use_last_error=True)
user32.SetProcessDPIAware()
ctypes.OleDLL('ole32').CoInitialize(None)       # or every file has the blank icon (iconOf)

HANDLE = ctypes.c_void_p
for library, name, result, arguments in (
        (user32, 'GetDC', HANDLE, [HANDLE]),
        (user32, 'ReleaseDC', ctypes.c_int, [HANDLE, HANDLE]),
        (gdi32, 'CreateCompatibleDC', HANDLE, [HANDLE]),
        (gdi32, 'CreateCompatibleBitmap', HANDLE, [HANDLE, ctypes.c_int, ctypes.c_int]),
        (gdi32, 'SelectObject', HANDLE, [HANDLE, HANDLE]),
        (gdi32, 'BitBlt', wintypes.BOOL, [HANDLE] + [ctypes.c_int] * 4 + [HANDLE] + [ctypes.c_int] * 2 + [wintypes.DWORD]),
        (gdi32, 'GetDIBits', ctypes.c_int, [HANDLE, HANDLE, wintypes.UINT, wintypes.UINT, HANDLE, HANDLE, wintypes.UINT]),
        (gdi32, 'DeleteObject', wintypes.BOOL, [HANDLE]),
        (gdi32, 'DeleteDC', wintypes.BOOL, [HANDLE]),
        (user32, 'SendMessageTimeoutW', wintypes.LPARAM,
         [HANDLE, wintypes.UINT, wintypes.WPARAM, HANDLE, wintypes.UINT, wintypes.UINT, HANDLE]),
        (user32, 'PostMessageW', wintypes.BOOL, [HANDLE, wintypes.UINT, wintypes.WPARAM, HANDLE]),
        (user32, 'GetForegroundWindow', ctypes.c_size_t, []),
        (user32, 'GetAncestor', ctypes.c_size_t, [HANDLE, wintypes.UINT]),
        (user32, 'GetClipboardData', HANDLE, [wintypes.UINT]),
        (kernel32, 'GlobalLock', HANDLE, [HANDLE]),
        (kernel32, 'GlobalUnlock', wintypes.BOOL, [HANDLE]),
        (kernel32, 'CreateFileW', HANDLE, [wintypes.LPCWSTR] + [wintypes.DWORD] * 2 + [HANDLE] + [wintypes.DWORD] * 2 + [HANDLE]),
        (kernel32, 'CloseHandle', wintypes.BOOL, [HANDLE])):
    function = getattr(library, name)
    function.restype, function.argtypes = result, arguments
WINDOW_PROC = ctypes.WINFUNCTYPE(wintypes.BOOL, HANDLE, HANDLE)

OUT = os.path.abspath(os.environ.get('B5_OUT', 'out'))
os.makedirs(OUT, exist_ok=True)
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
with open(os.path.join(ROOT, 'Blocks5', 'src', 'main.cpp'), encoding='ascii') as f:
    VERSION = re.search(r'p_localVersion = "([^"]*)"', f.read()).group(1)
DOCUMENTS = ctypes.create_unicode_buffer(260)
shell32.SHGetFolderPathW(None, 5, None, 0, DOCUMENTS)       # CSIDL_PERSONAL
HOME = os.path.join(DOCUMENTS.value, 'Blocks 5')


# --- What a test says ------------------------------------------------------

problems = []


def ok(text):
    print('  . ' + text, flush=True)


def note(text):
    problems.append(text)
    print('  ! ' + text, flush=True)
    if os.environ.get('GITHUB_ACTIONS') == 'true': print('::error::' + text.replace('\n', '%0A'), flush=True)


def check(condition, text, otherwise=''):
    """One line for the log. True if the condition held."""
    if condition: ok(text)
    else: note('NOT: ' + text + (' - ' + str(otherwise) if otherwise != '' else ''))
    return bool(condition)


def section(text):
    print('\n' + text, flush=True)


def finish():
    print('\n%s' % ('%d problem(s)' % len(problems) if problems else 'OK'))
    sys.exit(1 if problems else 0)


def waitFor(condition, seconds, step=0.2):
    """What the condition answers once it is something, or None."""
    end = time.monotonic() + seconds
    while True:
        value = condition()
        if value: return value
        if time.monotonic() > end: return None
        time.sleep(step)


# --- Windows ---------------------------------------------------------------

class Window:
    def __init__(self, handle):
        self.handle = handle

    def _name(self, function):
        buffer = ctypes.create_unicode_buffer(512)
        function(HANDLE(self.handle), buffer, 512)
        return buffer.value

    @property
    def title(self): return self._name(user32.GetWindowTextW)

    @property
    def kind(self): return self._name(user32.GetClassNameW)

    @property
    def process(self):
        pid = wintypes.DWORD()
        user32.GetWindowThreadProcessId(HANDLE(self.handle), ctypes.byref(pid))
        return pid.value

    @property
    def visible(self): return bool(user32.IsWindowVisible(HANDLE(self.handle)))

    @property
    def exists(self): return bool(user32.IsWindow(HANDLE(self.handle)))

    @property
    def text(self):
        """What a control holds, which GetWindowText cannot say across processes."""
        length = ctypes.c_size_t()
        user32.SendMessageTimeoutW(HANDLE(self.handle), 0x000E, 0, None, 2, 5000, ctypes.byref(length))
        buffer = ctypes.create_unicode_buffer(length.value + 1)
        user32.SendMessageTimeoutW(HANDLE(self.handle), 0x000D, length.value + 1, buffer, 2, 5000, ctypes.byref(length))
        return buffer.value

    @property
    def rect(self):
        """x, y, width and height on the screen, frame included."""
        r = wintypes.RECT()
        user32.GetWindowRect(HANDLE(self.handle), ctypes.byref(r))
        return r.left, r.top, r.right - r.left, r.bottom - r.top

    @property
    def client(self):
        """The same without the frame."""
        r, p = wintypes.RECT(), wintypes.POINT(0, 0)
        user32.GetClientRect(HANDLE(self.handle), ctypes.byref(r))
        user32.ClientToScreen(HANDLE(self.handle), ctypes.byref(p))
        return p.x, p.y, r.right, r.bottom

    def children(self):
        found = []
        user32.EnumChildWindows(HANDLE(self.handle), WINDOW_PROC(lambda h, _: found.append(Window(h)) or True), None)
        return found

    def child(self, text, kind=None):
        """The visible control with this caption, its shortcut's ampersand and
        the arrow of the setup's buttons aside."""
        for c in self.children():
            if c.visible and c.text.replace('&', '').replace(' >', '') == text and (not kind or c.kind == kind): return c
        return None

    def click(self):
        Window(user32.GetAncestor(self.handle, 2)).activate()       # GA_ROOT
        x, y, w, h = self.rect
        clickAt(x + w // 2, y + h // 2)

    def activate(self):
        """To the front. Windows lets only the program with the last input do
        that, and an Alt pressed on the way makes that this one."""
        if user32.GetForegroundWindow() == self.handle: return
        user32.keybd_event(0x12, 0, 0, 0)
        user32.SetForegroundWindow(HANDLE(self.handle))
        user32.keybd_event(0x12, 0, 2, 0)
        time.sleep(0.5)

    def close(self, seconds=20):
        """As its X does. True once it is gone."""
        user32.PostMessageW(self.handle, 0x0010, 0, None)
        return waitFor(lambda: not self.exists, seconds)

    def __repr__(self): return '%s "%s"' % (self.kind, self.title)


def windows():
    found = []
    user32.EnumWindows(WINDOW_PROC(lambda h, _: found.append(Window(h)) or True), None)
    return [w for w in found if w.visible]


def findWindow(title=None, process=None, kind=None):
    for w in windows():
        if title is not None and w.title != title: continue
        if process is not None and w.process != process: continue
        if kind is not None and w.kind != kind: continue
        return w
    return None


class Process:
    """One that something else has started, by its number."""
    def __init__(self, number):
        self.handle = kernel32.OpenProcess(0x101000, False, number)     # SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION

    def ends(self, seconds=20):
        """The exit code, or None where it goes on."""
        code = wintypes.DWORD()
        if kernel32.WaitForSingleObject(self.handle, seconds * 1000) != 0: return None
        kernel32.GetExitCodeProcess(self.handle, ctypes.byref(code))
        return code.value


def waitWindow(seconds, **what):
    return waitFor(lambda: findWindow(**what), seconds)


def foreground():
    return Window(user32.GetForegroundWindow())


def setting(root, key, name, value):
    """One of Windows' own settings, a number or a text. A text that is there
    already keeps its type, since Windows passes over some that have another."""
    with winreg.CreateKeyEx(root, key, access=winreg.KEY_READ | winreg.KEY_WRITE) as k:
        kind = winreg.REG_DWORD if isinstance(value, int) else winreg.REG_SZ
        try: kind = winreg.QueryValueEx(k, name)[1]
        except FileNotFoundError: pass
        winreg.SetValueEx(k, name, 0, kind, value)


def prepare():
    """Out of the way with what greets a new account: Edge shows a page of its
    own in place of the one it is given, and Windows 11 puts one over the
    whole screen, in front of everything, and opens the start menu some
    seconds after it. A minute or two later it starts wsl.exe, whose window
    takes the focus and with it a click, a key or the video being recorded, so
    a program that does nothing starts in its place."""
    setting(winreg.HKEY_LOCAL_MACHINE, r'Software\Policies\Microsoft\Edge', 'HideFirstRunExperience', 1)
    setting(winreg.HKEY_LOCAL_MACHINE,
            r'Software\Microsoft\Windows NT\CurrentVersion\Image File Execution Options\wsl.exe',
            'Debugger', 'systray.exe')

    def covered(): return foreground().kind == 'Windows.UI.Core.CoreWindow'
    if not covered(): return
    shoot('welcome')
    foreground().close(5)
    time.sleep(2)
    if waitFor(covered, 20):
        shoot('start-menu')
        press('Escape')
    check(not covered(), "Windows' welcome is out of the way", foreground())


# --- Pictures --------------------------------------------------------------

def screenSize():
    return user32.GetSystemMetrics(0), user32.GetSystemMetrics(1)


def grab(rect=None):
    """The screen or a part of it: width, height and rows of RGB."""
    x, y, w, h = rect or ((0, 0) + screenSize())
    screen = user32.GetDC(None)
    memory = gdi32.CreateCompatibleDC(screen)
    bitmap = gdi32.CreateCompatibleBitmap(screen, w, h)
    old = gdi32.SelectObject(memory, bitmap)
    gdi32.BitBlt(memory, 0, 0, w, h, screen, x, y, 0x40CC0020)      # SRCCOPY | CAPTUREBLT
    gdi32.SelectObject(memory, old)
    pixels = ctypes.create_string_buffer(w * h * 4)
    header = struct.pack('<IiiHHIIiiII', 40, w, -h, 1, 32, 0, 0, 0, 0, 0, 0)
    gdi32.GetDIBits(screen, bitmap, 0, h, pixels, ctypes.create_string_buffer(header, 40), 0)
    gdi32.DeleteObject(bitmap)
    gdi32.DeleteDC(memory)
    user32.ReleaseDC(None, screen)
    rgb = bytearray(w * h * 3)
    raw = pixels.raw
    rgb[0::3], rgb[1::3], rgb[2::3] = raw[2::4], raw[1::4], raw[0::4]
    return w, h, bytes(rgb)


def save(name, picture):
    w, h, rgb = picture
    rows = b''.join(b'\0' + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    with open(os.path.join(OUT, name + '.png'), 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(rows, 6)) + chunk(b'IEND', b''))


def shoot(name, window=None):
    """A picture of the screen, or of a window, among what the run leaves."""
    picture = grab(window.rect if window else None)
    save(name, picture)
    return picture


def colours(picture):
    """How many colours a picture has: a window that shows nothing has a few."""
    w, h, rgb = picture
    return len(set(rgb[i:i + 3] for i in range(0, len(rgb), 3 * 7)))


# --- The mouse and the keys ------------------------------------------------

class KeyInput(ctypes.Structure):
    _fields_ = [('vk', wintypes.WORD), ('scan', wintypes.WORD), ('flags', wintypes.DWORD),
                ('time', wintypes.DWORD), ('extra', ctypes.c_size_t)]


class MouseInput(ctypes.Structure):
    _fields_ = [('dx', wintypes.LONG), ('dy', wintypes.LONG), ('data', wintypes.DWORD),
                ('flags', wintypes.DWORD), ('time', wintypes.DWORD), ('extra', ctypes.c_size_t)]


class Input(ctypes.Structure):
    class Either(ctypes.Union):
        _fields_ = [('key', KeyInput), ('mouse', MouseInput)]
    _fields_ = [('type', wintypes.DWORD), ('either', Either)]


KEYS = {'Escape': 0x1B, 'Return': 0x0D, 'Space': 0x20, 'Tab': 0x09, 'Alt': 0x12, 'Ctrl': 0x11, 'Shift': 0x10,
        'Left': 0x25, 'Up': 0x26, 'Right': 0x27, 'Down': 0x28, 'Home': 0x24, 'End': 0x23, 'Back': 0x08}
KEYS.update(('F%d' % i, 0x6F + i) for i in range(1, 13))
KEYS.update((c, ord(c)) for c in 'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789')
EXTENDED = {'Left', 'Up', 'Right', 'Down', 'Home', 'End'}


def send(event):
    if user32.SendInput(1, ctypes.byref(event), ctypes.sizeof(Input)) != 1:
        note('Windows took no input: error %d' % ctypes.get_last_error())


def key(name, down):
    vk = KEYS[name]
    event = Input(type=1)
    event.either.key = KeyInput(vk, user32.MapVirtualKeyW(vk, 0), (1 if name in EXTENDED else 0) | (0 if down else 2), 0, 0)
    send(event)


def press(chord, held=0.06, rest=1.0):
    """'Escape', or 'Alt+Return'. As long as a tap takes: SDL repeats a key
    held for 140 ms."""
    names = chord.split('+')
    for n in names[:-1]:
        key(n, True)
        time.sleep(0.05)
    key(names[-1], True)
    time.sleep(held)
    key(names[-1], False)
    for n in reversed(names[:-1]):
        time.sleep(0.05)
        key(n, False)
    time.sleep(rest)


def typeText(text):
    """Characters, whatever keys the keyboard has for them."""
    for c in text:
        for flags in (4, 6):        # KEYEVENTF_UNICODE, down and up
            event = Input(type=1)
            event.either.key = KeyInput(0, ord(c), flags, 0, 0)
            send(event)
        time.sleep(0.03)


def button(flags):
    event = Input(type=0)
    event.either.mouse = MouseInput(0, 0, 0, flags, 0, 0)
    send(event)


def clickAt(x, y, rest=0.8):
    # Resting before the press: the game reads the mouse once a tick.
    user32.SetCursorPos(x, y)
    time.sleep(0.2)
    button(2)
    time.sleep(0.15)
    button(4)
    time.sleep(rest)


# Where the main menu's windows have these buttons, in the game's 640x480.
CRT_NO_THANKS = 452, 312
WHATS_NEW_OK = 97, 445


def clickPicture(window, x, y):
    """A click on a pixel of the game's 640x480. A release build cannot be
    asked where its buttons are, so they stand in the tests as numbers."""
    window.activate()
    left, top, w, h = window.client
    scale = min(w / 640, h / 480)
    clickAt(round(left + w / 2 + (x - 320) * scale), round(top + h / 2 + (y - 240) * scale))


def clipboard():
    if not user32.OpenClipboard(None): return None
    try:
        handle = user32.GetClipboardData(13)        # CF_UNICODETEXT
        if not handle: return None
        text = ctypes.wstring_at(kernel32.GlobalLock(handle))
        kernel32.GlobalUnlock(handle)
        return text
    finally:
        user32.CloseClipboard()


# --- The game --------------------------------------------------------------

SOFTWARE = ('opengl32.dll', 'libgallium_wgl.dll')
# For every program started from here on: Mesa would rather try Direct3D 12.
os.environ['GALLIUM_DRIVER'] = 'llvmpipe'


def held(path):
    """Whether a program has a file open in a way that keeps it from being
    deleted."""
    handle = kernel32.CreateFileW(path, 0x10000, 7, None, 3, 0, None)      # DELETE, shared, OPEN_EXISTING
    if handle == HANDLE(-1).value: return ctypes.get_last_error() == 32     # ERROR_SHARING_VIOLATION
    kernel32.CloseHandle(handle)
    return False


def removed(path):
    """Whether a file is gone now, which it cannot be while a program has it."""
    try:
        os.remove(path)
    except FileNotFoundError:
        return True
    except PermissionError:
        return False
    return True


def software(folder, mesa):
    """Mesa's OpenGL in software beside the game, for a machine without a
    graphics card. Without a folder of Mesa's, it goes away again, and Windows
    11 on ARM still translates it for a while after the game has ended."""
    for name in SOFTWARE:
        if mesa: shutil.copy(os.path.join(mesa, name), folder)
        elif not waitFor(lambda: removed(os.path.join(folder, name)), 90): note('%s stays in use' % name)


def home(version=None, files=()):
    """The user directory of somebody who has played this version last, with
    these (name, content) on top or in place of its own, or of nobody."""
    shutil.rmtree(HOME, ignore_errors=True)
    if not version: return
    for name in ('levels/campaigns', 'levels/skins', 'screenshots', 'videos'): os.makedirs(os.path.join(HOME, name))
    for name, content in (('.initialized', version), ('.crt_offered', '1')) + tuple(files):
        with open(os.path.join(HOME, name), 'w', encoding='latin-1') as f: f.write(content)


def browser(title):
    """Waits for the browser to show a page of this title in front of
    everything, and closes it."""
    window = waitFor(lambda: foreground().title.startswith(title) and foreground(), 60)
    time.sleep(2)
    shoot('browser-%d' % len(glob.glob(os.path.join(OUT, 'browser-*'))))
    if check(window, 'the browser shows "%s", in front' % title, foreground()): window.close(5)


class FileInfo(ctypes.Structure):
    _fields_ = [('icon', HANDLE), ('index', ctypes.c_int), ('attributes', wintypes.DWORD),
                ('name', ctypes.c_wchar * 260), ('type', ctypes.c_wchar * 80)]


def iconOf(path):
    """The number that Windows has given the icon it shows for a file."""
    info = FileInfo()
    shell32.SHGetFileInfoW(path, 0, ctypes.byref(info), ctypes.sizeof(info), 0x4000)    # SHGFI_SYSICONINDEX
    return info.index


def inHome(name):
    path = os.path.join(HOME, name)
    if not os.path.exists(path): return None
    with open(path, encoding='latin-1') as f: return f.read()


def complaints():
    """The lines of log.txt that say something is wrong. These machines have
    no sound device, which is no complaint of the game's."""
    return [l.strip() for l in log().splitlines() if any(w in l for w in ('ERROR', 'WARNING', 'FATAL', 'exception'))
            and 'Could not open audio device' not in l and 'Could not open loopback capture' not in l]


def log():
    """What the game has written down, or nothing."""
    try:
        with open(os.path.join(HOME, 'log.txt'), encoding='latin-1') as f: return f.read()
    except OSError:
        return ''


class Game:
    """A running game. With hooks, a build that has them (testhooks.cpp) can
    be asked what it shows and be clicked by element name."""

    def __init__(self, exe, *arguments, hooks=False, environment=None, folder=None):
        self.exe = exe
        self.hooks = None
        env = dict(os.environ, **(environment or {}))
        if hooks:
            self.hooks = os.path.join(OUT, 'hook')
            os.makedirs(self.hooks, exist_ok=True)
            for name in ('request', 'response'): self._remove(name)
            env['B5_TEST_DIR'] = self.hooks
            # A port nothing listens on, so that no run asks the website
            # unless it means to.
            env.setdefault('B5_UPDATE_URL', 'http://127.0.0.1:9/version.txt')
            if not env['B5_UPDATE_URL']: del env['B5_UPDATE_URL']
        # What a debug build prints stands in log.txt as well.
        self.process = subprocess.Popen([exe] + list(arguments), cwd=folder or os.path.dirname(exe), env=env,
                                        stdout=subprocess.DEVNULL)
        self.serial = 0
        self.tree = None
        self.window = None

    @property
    def running(self): return self.process.poll() is None

    def waitWindow(self, seconds=60):
        """The game's own window, SDL's."""
        self.window = waitFor(lambda: findWindow(process=self.process.pid, kind='SDL_app') or not self.running, seconds)
        if self.window is True: self.window = None
        return self.window

    def ends(self, seconds=20):
        """The exit code, or None where the game goes on, which stops it."""
        try:
            return self.process.wait(seconds)
        except subprocess.TimeoutExpired:
            self.stop()
            return None

    def stop(self):
        if self.running: self.process.kill()
        self.process.wait()

    # Windows 11 opens a window of its own now and then, so the game comes to
    # the front before it gets a key or a click.
    def press(self, chord, rest=1.0):
        self.window.activate()
        press(chord, rest=rest)

    def _remove(self, name):
        path = os.path.join(self.hooks, name)
        # The game may have it open for just this moment.
        return waitFor(lambda: removed(path), 5, 0.01)

    def ask(self, request, seconds=10):
        """The hooks' answer to a request, or None. It is renamed into place
        and numbered for the reasons LinuxBuild/test/harness.sh gives."""
        self.serial += 1
        serial = '#%d-%d' % (self.process.pid, self.serial)
        self._remove('response')
        temporary = os.path.join(self.hooks, 'request.tmp')
        with open(temporary, 'w', encoding='latin-1', newline='\n') as f: f.write('%s %s\n' % (serial, request))
        os.replace(temporary, os.path.join(self.hooks, 'request'))

        asked = time.time()

        def answer():
            if not self.running: return (None,)
            # The game stands still behind another window and answers nothing.
            if time.time() - asked > 1 and self.window: self.window.activate()
            try:
                with open(os.path.join(self.hooks, 'response'), encoding='latin-1', newline='') as f: text = f.read()
            except OSError:
                return None
            first, _, rest = text.partition('\n')
            return (rest,) if first == serial else None
        got = waitFor(answer, seconds, 0.02)
        return got[0] if got else None

    def look(self):
        """The GUI tree, by element name in self.elements."""
        text = self.ask('dump')
        if text is None: raise GameStopped(self)
        self.tree = json.loads(text)
        self.elements = dict((e['path'], e) for e in self.tree['elements'])
        return self.tree

    def reaches(self, state, seconds):
        """Whether the game gets to this state, a class name such as GS_Menu."""
        def reached():
            if not self.running: raise GameStopped(self)
            text = self.ask('dump', 5)
            return text and json.loads(text)['state'] == state
        return bool(waitFor(reached, seconds))

    def waitState(self, state, seconds=60):
        return check(self.reaches(state, seconds), 'the game gets to %s' % state)

    def element(self, path):
        self.look()
        return self.elements[path]

    def click(self, path, rest=0.8, row=None):
        """An element by its name, in the middle or on a row of a list."""
        self.look()
        element = self.elements.get(path)
        if not element or not element['shown'] or not element['active']:
            note('%s cannot be clicked' % path)
            return False
        x, y, w, h = element['rect']
        middle = '%d %d' % (x + w // 2, y + h // 2)
        if not waitFor(lambda: self.ask('hit ' + middle) == path, 3):
            note('a click on %s would go to %s' % (path, self.ask('hit ' + middle)))
            return False
        self.window.activate()
        x, y, w, h = element['win']
        cx, cy, _, _ = self.window.client
        clickAt(cx + x + w // 2, cy + y + (h // 2 if row is None else row * element['lineHeight'] + 8), rest)
        return True

    def frame(self, name):
        """The game's own picture, 640x480 whatever the window's size."""
        path = os.path.join(OUT, name + '.png')
        answer = self.ask('shot ' + path.replace('\\', '/'), 30)
        if answer is None: raise GameStopped(self)
        if answer != 'ok\n': note('no picture %s: %r' % (name, answer))
        return path


class GameStopped(Exception):
    def __init__(self, game):
        self.game = game
        code = game.process.poll()
        super().__init__('the game does not answer' if code is None else 'the game ended with %s' % code)
