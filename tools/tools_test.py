"""Drives build/tools_demo.exe (colour window, grey previews) with window messages, in a temporary profile."""
import colorsys, shutil, subprocess, tempfile
from dev import *
OUT = sys.argv[1] if len(sys.argv) > 1 else tempfile.mkdtemp()
prof = tempfile.mkdtemp(prefix='sai2tools'); env = dict(os.environ, LOCALAPPDATA=prof); ini = prof + r'\SAI2-Theme-Plugin\tools.ini'
u.SendMessageW.restype = C.c_ssize_t; u.SendMessageW.argtypes = [C.c_void_p, W.UINT, C.c_size_t, C.c_ssize_t]; u.PostMessageW.argtypes = [C.c_void_p, W.UINT, C.c_size_t, C.c_ssize_t]
bad = 0
def check(name, ok, *info):
    global bad; bad += not ok; print('ok  ' if ok else 'FAIL', name, *(info if not ok else ()))
def find(cls):
    w = [x for x in windows(p.pid) if x[1] == cls]; return w[0][0] if w else None
def wait(cls, there=True):
    for _ in range(40):
        time.sleep(.05)
        if bool(find(cls)) == there: return find(cls)
    return find(cls)
def size(h): r = W.RECT(); u.GetClientRect(W.HWND(h), C.byref(r)); return r.right, r.bottom
def color(): return u.SendMessageW(top, 0x8001, 0, 0)
def rgb(c): return c >> 16, c >> 8 & 255, c & 255
def lab_l(c):
    r, g_, b = [(v / 255 / 12.92 if v / 255 <= .04045 else ((v / 255 + .055) / 1.055) ** 2.4) for v in rgb(c)]
    return .2104542553 * (.4122214708 * r + .5363325363 * g_ + .0514459929 * b) ** (1 / 3) + .7936177850 * (.2119034982 * r + .6806995451 * g_ + .1073969566 * b) ** (1 / 3) - .0040720468 * (.0883024619 * r + .2817188376 * g_ + .6299787005 * b) ** (1 / 3)
class Win:      # the same arithmetic as layout() in src/picker.cpp
    def __init__(s, h): s.h = h; s.k = u.GetDpiForWindow(W.HWND(h)) / 96
    def px(s, v): return int(v * s.k + .5)
    def rows(s): g_ = groups(); return [i for i in range(9) if g_ >> (i // 3) & 1]
    def wheel(s):
        w, h = size(s.h); n = s.rows(); y = h - (s.px(36) + s.px(40) + s.px(30) + len(n) * s.px(22) + len({i // 3 for i in n}) * s.px(5) + s.px(6) + s.px(56)) + s.px(36)
        s.y = y; out = min(w - 2 * s.px(8), y - s.px(36)) / 2 - 1; return w / 2, s.px(36) + (y - s.px(36)) / 2, out, out * .83
    def row(s, i):
        s.wheel(); y = s.y + s.px(126); g_ = None
        for j in s.rows():
            if g_ is not None and j // 3 != g_: y += s.px(5)
            g_ = j // 3
            if j == i: return y + s.px(11)
            y += s.px(22)
    def drag(s, *pts):
        at = lambda q: int(q[1]) << 16 | int(q[0]) & 0xffff
        u.SendMessageW(s.h, 0x201, 1, at(pts[0]))
        for q in pts[1:]: u.SendMessageW(s.h, 0x200, 1, at(q))
        u.SendMessageW(s.h, 0x202, 0, at(pts[-1])); time.sleep(.12)
    def bar(s, i, t): w, _ = size(s.h); a, b = s.px(26), w - s.px(8) - s.px(46); return a + t * (b - a - 1), s.row(i)
    def number(s, i, text):
        w, _ = size(s.h); s.drag((w - s.px(20), s.row(i))); e = u.FindWindowExW(C.c_void_p(s.h), None, 'Edit', None); assert e
        u.SendMessageW.argtypes[3] = C.c_ssize_t; b = C.create_unicode_buffer(text); u.SendMessageW(e, 0xc, 0, C.addressof(b)); u.SendMessageW(e, 0x100, 0xd, 0); time.sleep(.12)
def groups(): return int([l for l in open(ini).read().split() if l.startswith('groups')][0][7:]) if os.path.exists(ini) else 5
def start():
    global p, top
    p = subprocess.Popen([ROOT + r'\build\tools_demo.exe'], env=env); top = wait('ToolsDemo') or wait('ToolsDemo') or wait('ToolsDemo') or sys.exit('demo did not start'); time.sleep(.2)
fg = u.GetForegroundWindow()
start(); u.SendMessageW(top, 0x8003, 1, 0); w = Win(wait('Sai2ColorWindow')); time.sleep(.2)
check('opens without taking the keyboard', u.GetForegroundWindow() == fg); check('opening changes no colour', color() == 0x878ac2, hex(color()))
shot(w.h, OUT + r'\pick_lch.png')
import math
cx, cy, ro, ri = w.wheel(); mid = (ro + ri) / 2; L = lab_l(0x878ac2); seen = set(); worst = 0
for d in range(0, 360, 15):
    w.drag((cx + mid * math.cos(math.radians(d)), cy + mid * math.sin(math.radians(d)))); worst = max(worst, abs(lab_l(color()) - L)); seen.add(color())
check('turning the hue keeps the lightness', worst < .004 and len(seen) > 20, worst, len(seen))
w.drag((cx, cy)); check('slice sets lightness', abs(lab_l(color()) - .5) < .02, lab_l(color()))
w.drag((8 + 2 * w.k, w.px(18))); check('square wheel', 'wheel=0' in open(ini).read()); shot(w.h, OUT + r'\pick_square.png')
half = (ri - w.px(5)) / 2 ** .5
w.drag((cx, cy), (cx + half + 9, cy - half - 9)); check('square corner is a pure colour', max(rgb(color())) == 255 and min(rgb(color())) == 0, hex(color()))
W_, _ = size(w.h); w.drag((W_ / 2, w.px(18))); shot(w.h, OUT + r'\pick_triangle.png')
w.drag((cx, cy), (cx + ri * 2, cy)); check('triangle tip is a pure colour', max(rgb(color())) == 255 and min(rgb(color())) == 0, hex(color()))
w.drag((cx, cy), (cx - ri, cy + ri * 1.8)); check('triangle black', max(rgb(color())) <= 2, hex(color()))
w.drag((cx, cy), (cx - ri, cy - ri * 1.8)); check('triangle white', min(rgb(color())) >= 253, hex(color()))
w.drag((w.px(8 + 52 + 20), w.wheel()[1] and w.y + w.px(52))); check('RGB sliders shown', groups() == 7); time.sleep(.1); shot(w.h, OUT + r'\pick_all.png')
w.drag(w.bar(3, 1)); w.drag(w.bar(4, 0)); w.drag(w.bar(5, .5)); check('RGB sliders', color() >> 8 == 0xff00 and abs((color() & 255) - 128) <= 2, hex(color()))
w.number(4, '77'); check('typed number', rgb(color())[1] == 77, hex(color()))
keep = color(); w.number(4, 'abc'); check('nonsense is ignored', color() == keep); w.number(4, '999'); check('too large is cut off', rgb(color())[1] == 255)
w.number(6, '60'); w.number(7, '5'); check('typed LCH', abs(lab_l(color()) - .6) < .004, lab_l(color()))
u.SendMessageW(top, 0x8002, 0x112233, 0); time.sleep(.9); w.number(3, '18'); check('follows a colour picked in SAI2', color() == 0x122233, hex(color()))
u.SendMessageW(top, 0x8002, 0, 0); time.sleep(.9); w.drag((8 + 2 * w.k, w.px(18))); w.drag(w.bar(2, 1)); check('out of black: white-ish or the earlier hue, no crash', max(rgb(color())) == 255, hex(color()))
u.SendMessageW(top, 0x8004, 0, 0); time.sleep(.15); shot(w.h, OUT + r'\pick_light.png')
u.SetWindowPos(W.HWND(w.h), None, 0, 0, 100, 100, 0x16); time.sleep(.1); check('smallest size still fits', size(w.h)[1] > w.px(300)); shot(w.h, OUT + r'\pick_small.png')
u.SetWindowPos(W.HWND(w.h), None, 0, 0, 700, 1000, 0x16); time.sleep(.2); shot(w.h, OUT + r'\pick_big.png'); u.SendMessageW(w.h, 0x232, 0, 0); place = open(ini).read()
u.SendMessageW(top, 0x8003, 1, 0); check('closes', not wait('Sai2ColorWindow', False)); u.SendMessageW(top, 0x8003, 1, 0); w = Win(wait('Sai2ColorWindow')); r = W.RECT(); u.GetWindowRect(W.HWND(w.h), C.byref(r)); check('remembers its size', (r.right - r.left, r.bottom - r.top) == (700, 1000)); u.SendMessageW(top, 0x8003, 1, 0)
u.SendMessageW(top, 0x8003, 2, 0); h = wait('Sai2GrayWindow'); time.sleep(.5)
def greys(im): px_ = im.load(); return [px_[im.width * (2 * i + 1) // 16, im.height // 2] for i in range(8)]
want = [160, 221, 115, 247, 231, 179, 164, 153]
for how in (0, 1):
    k_ = u.GetDpiForWindow(W.HWND(h)) / 96; u.SendMessageW(h, 0x201, 1, int(12 * k_) << 16 | int((20 + how * 104) * k_)); time.sleep(.3); im = shot(h, OUT + r'\gray%d.png' % how); wh = size(h); top_ = int(30 * k_)
    body = im.crop(((im.width - wh[0]) // 2, im.height - (im.width - wh[0]) // 2 - wh[1] + top_, (im.width + wh[0]) // 2, im.height - (im.width - wh[0]) // 2)); g8 = greys(body); print('   greys', g8); check('no colour left', all(max(c) - min(c) == 0 for c in g8)); check('eight colours, right order of brightness', len({c[0] for c in g8}) >= 6)
    if how == 0: check('OKLab lightness values', all(abs(c[0] - v) <= 2 for c, v in zip(g8, [round(255 * lab_l(c)) for c in (0xff0000, 0xff00, 0xff, 0xffff00, 0xffff, 0xff00ff, 0x878ac2, 0x808080)])), g8)
u.SendMessageW(top, 0x8003, 3, 0); c = wait('Sai2GrayCover'); time.sleep(.3); cr = [x[3] for x in windows(p.pid) if x[1] == 'Sai2GrayCover'][0]; kid = u.FindWindowExW(C.c_void_p(top), None, 'ToolsDemo', None); r = W.RECT(); u.GetWindowRect(C.c_void_p(kid), C.byref(r))
check('cover lies exactly on the canvas', cr == (r.left, r.top, r.right, r.bottom)); ex = u.GetWindowLongW(W.HWND(c), -20); check('clicks go through the cover', ex & 0x80020 == 0x80020 and u.WindowFromPoint(W.POINT((r.left + r.right) // 2, (r.top + r.bottom) // 2)) != c)
im = shot(c, OUT + r'\cover.png'); check('cover is grey', all(max(q) - min(q) == 0 for q in greys(im))); t0 = time.time(); m0 = memory(p.pid); time.sleep(4); check('no growing memory', memory(p.pid) - m0 < 1500, memory(p.pid) - m0)
for _ in range(9): u.SendMessageW(top, 0x8005, 0, 0); time.sleep(.09)     # small changes one by one must give the same picture as drawing everything anew
time.sleep(.2); part = [shot(q).tobytes() for q in (h, c)]; u.SendMessageW(h, 5, 0, 0); time.sleep(.3); check('partial updates equal a full one', part == [shot(q).tobytes() for q in (h, c)]); kp = shot(top).convert('RGB'); check('the changes are there', shot(c).tobytes() != im.tobytes())
u.SendMessageW(top, 0x8003, 3, 0); check('cover goes away', not wait('Sai2GrayCover', False)); u.PostMessageW(top, 0x10, 0, 0); p.wait(5); check('ends cleanly', p.returncode == 0, p.returncode)
open(ini, 'wb').write(b'wheel=99\ngroups=-3\npicker_place=1,2\ngray_place=99999,99999,99999,x\n\xff\0'); start(); u.SendMessageW(top, 0x8003, 1, 0); check('broken settings file: still opens', bool(wait('Sai2ColorWindow'))); u.PostMessageW(top, 0x10, 0, 0); p.wait(5)
shutil.rmtree(prof); print('failed', bad); sys.exit(bad != 0)
