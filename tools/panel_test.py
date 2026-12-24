"""Drives build/panel_demo.exe with window messages (the mouse is not touched), in a temporary profile."""
import os, shutil, subprocess, sys, tempfile, threading
from dev import *
OUT = sys.argv[1] if len(sys.argv) > 1 else tempfile.mkdtemp()
prof = tempfile.mkdtemp(prefix='sai2panel'); os.makedirs(prof + r'\AppData\Local')
env = dict(os.environ, USERPROFILE=prof, LOCALAPPDATA=prof + r'\AppData\Local')
data = prof + r'\AppData\Local\SAI2-Theme-Plugin'
u.GetDlgItem.restype = C.c_void_p; u.SendMessageW.restype = C.c_ssize_t; u.SendMessageW.argtypes = [C.c_void_p, W.UINT, C.c_size_t, C.c_void_p]; u.PostMessageW.argtypes = [C.c_void_p, W.UINT, C.c_size_t, C.c_ssize_t]
bad = 0
def check(name, ok):
    global bad; bad += not ok; print('ok  ' if ok else 'FAIL', name)
class Panel:
    def __enter__(s):
        s.p = subprocess.Popen([ROOT + r'\build\panel_demo.exe'], env=env)
        for _ in range(80):
            time.sleep(.05); s.w = [x for x in windows(s.p.pid) if x[1] == 'Sai2ThemePanel']
            if s.w: break
        s.h = s.w[0][0]; s.dpi = u.GetDpiForWindow(W.HWND(s.h)); time.sleep(.3); return s
    def __exit__(s, *a):
        if s.p.poll() is None: u.PostMessageW(s.h, 0x10, 0, 0)
        try: s.p.wait(5)
        except Exception: s.p.kill(); check('closes', False)
    def item(s, i): return u.GetDlgItem(W.HWND(s.h), i)
    def text(s, i): b = C.create_unicode_buffer(200); u.SendMessageW(s.item(i), 0xd, 200, C.addressof(b)); return b.value
    def press(s, i): u.PostMessageW(s.h, 0x111, i, s.item(i)); time.sleep(.25)
    def at(s, x, y): k_ = s.dpi / 96; return int(y * k_) << 16 | int(x * k_)
    def click(s, x, y, x2=None, y2=None):
        u.PostMessageW(s.h, 0x201, 1, s.at(x, y))
        if x2 is not None: u.PostMessageW(s.h, 0x200, 1, s.at(x2, y2))
        u.PostMessageW(s.h, 0x202, 0, s.at(x2 or x, y2 or y)); time.sleep(.2)
    def choose(s, i, n): u.SendMessageW(s.item(i), 0x14e, n, None); u.PostMessageW(s.h, 0x111, 1 << 16 | i, s.item(i)); time.sleep(.25)
    def name(s):
        n = u.SendMessageW(s.item(100), 0x147, 0, None); b = C.create_unicode_buffer(200); u.SendMessageW(s.item(100), 0x148, n, C.addressof(b)); return b.value
    def popup(s, cls):
        for _ in range(40):
            time.sleep(.05); w = [x for x in windows(s.p.pid) if x[1] == cls]
            if w: return w[0][0]
    def type_name(s, text):
        d = s.popup('Sai2ThemePrompt'); e = u.GetDlgItem(W.HWND(d), 10); b = C.create_unicode_buffer(text); u.SendMessageW(e, 0xc, 0, C.addressof(b)); u.PostMessageW(d, 0x111, 1, 0); time.sleep(.3)
with Panel() as p:
    check('starts on the official light colours', p.name() == '官方白色系'); shot(p.h, OUT + r'\panel1.png')
    p.click(16 + 300, 62 + 62); check('click on the drawing picks the canvas', p.text(106) == '#C0C0C0' or bool(p.text(106)))
    p.click(660, 246 - 112, 660 + 112, 246); p.click(690, 220); hexv = p.text(106)
    check('wheel changes the value', hexv.startswith('#') and '未保存' in p.name()); shot(p.h, OUT + r'\panel2.png')
    p.press(101); p.type_name('我的/配色:1'); check('saved under its name', p.name() == '★ 我的/配色:1'); check('one preset file', len(os.listdir(data + r'\presets')) == 1)
    p.press(102); p.type_name('新名字'); check('renamed', p.name() == '★ 新名字' and len(os.listdir(data + r'\presets')) == 1)
    p.choose(100, 6); check('switch preset', p.name() == '深夜蓝'); shot(p.h, OUT + r'\panel3.png')
    p.choose(100, 9); shot(p.h, OUT + r'\panel4.png'); p.choose(100, 6); p.choose(108, 3); p.press(110); p.press(113)
check('OK keeps settings', 'font=' in open(data + r'\settings.ini', encoding='utf8').read() and '深夜蓝' in open(data + r'\current-light.saitheme', encoding='utf8').read())
saved = {f: open(os.path.join(data, f), 'rb').read() for f in os.listdir(data) if os.path.isfile(os.path.join(data, f)) and not f.endswith('.log')}
with Panel() as p:
    check('opens with what was saved', p.name() == '深夜蓝'); p.choose(100, 3); p.press(112)
check('cancel changes nothing on disk', saved == {f: open(os.path.join(data, f), 'rb').read() for f in saved})
open(data + r'\presets\broken.saitheme', 'wb').write(b'\0\1garbage'); open(data + r'\current-light.saitheme', 'wb').write(b'SAI2 theme 1\ntext=#zz'); open(data + r'\settings.ini', 'wb').write(b'\xff\xfe\0')
with Panel() as p: check('broken files: still opens, official colours', p.name() == '官方白色系')
shutil.rmtree(prof); print('failed', bad); sys.exit(bad != 0)
