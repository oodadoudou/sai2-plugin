"""Picking from the screen covers all screens for a moment: runs only when nobody has touched mouse or keyboard for a while."""
import subprocess, tempfile, shutil
from dev import *
class LI(C.Structure): _fields_ = [('n', W.UINT), ('t', W.DWORD)]
i = LI(8, 0); u.GetLastInputInfo(C.byref(i)); idle = (k.GetTickCount() - i.t) / 1000
if idle < 45 and '--now' not in sys.argv: print('skipped: in use, idle %.0f s' % idle); sys.exit(2)
OUT = sys.argv[1]; prof = tempfile.mkdtemp(prefix='sai2tools'); p = subprocess.Popen([ROOT + r'\build\tools_demo.exe'], env=dict(os.environ, LOCALAPPDATA=prof)); bad = 0
u.SendMessageW.restype = C.c_ssize_t; u.SendMessageW.argtypes = [C.c_void_p, W.UINT, C.c_size_t, C.c_ssize_t]; u.PostMessageW.argtypes = [C.c_void_p, W.UINT, C.c_size_t, C.c_ssize_t]
def find(cls):
    for _ in range(60):
        w = [x for x in windows(p.pid) if x[1] == cls]
        if w: return w[0]
        time.sleep(.05)
def check(n, ok, *a):
    global bad; bad += not ok; print('ok  ' if ok else 'FAIL', n, *(a if not ok else ()))
top = find('ToolsDemo')[0]; u.SetWindowPos(W.HWND(top), C.c_void_p(-1), 0, 0, 0, 0, 0x13); u.SendMessageW(top, 0x8003, 1, 0); w = find('Sai2ColorWindow'); time.sleep(.4)
kid = u.FindWindowExW(C.c_void_p(top), None, 'ToolsDemo', None); r = W.RECT(); u.GetWindowRect(C.c_void_p(kid), C.byref(r)); k_ = u.GetDpiForWindow(W.HWND(w[0])) / 96
c = W.RECT(); u.GetClientRect(W.HWND(w[0]), C.byref(c)); y = c.bottom - int((40 + 30 + 6 * 22 + 10 + 6) * k_) + int(20 * k_); at = lambda x, y: int(y) << 16 | int(x) & 0xffff
def go(): u.PostMessageW(w[0], 0x201, 1, at(c.right - 40 * k_, y)); u.PostMessageW(w[0], 0x202, 0, 0); return find('Sai2ScreenPicker')
s = go(); check('picker opens over all screens', bool(s))
if s:
    x0, y0 = s[3][0], s[3][1]; sx = r.left + (r.right - r.left) * 3 // 16 - x0; sy = (r.top + r.bottom) // 2 - y0
    u.SendMessageW(s[0], 0x200, 0, at(sx, sy)); time.sleep(.15); im = shot(s[0]); q = W.POINT(); u.GetCursorPos(C.byref(q)); z = int(200 * k_)     # the real mouse has the last word on where the loupe is
    im.crop((max(0, q.x - x0 - z), max(0, q.y - y0 - z), q.x - x0 + z, q.y - y0 + z)).save(OUT + r'\loupe.png'); im.crop((max(0, sx - z), max(0, sy - z), sx + z, sy + z)).save(OUT + r'\loupe2.png'); del im
    u.SendMessageW(s[0], 0x202, 0, at(sx, sy)); time.sleep(.3); got = u.SendMessageW(top, 0x8001, 0, 0); check('takes exactly the colour under the cursor', got == 0x00ff00, hex(got)); check('goes away', not [q for q in windows(p.pid) if q[1] == 'Sai2ScreenPicker'])
    s = go(); u.PostMessageW(s[0], 0x100, 27, 0); time.sleep(.3); check('Esc cancels and changes nothing', u.SendMessageW(top, 0x8001, 0, 0) == 0x00ff00 and not [q for q in windows(p.pid) if q[1] == 'Sai2ScreenPicker'])
u.PostMessageW(top, 0x10, 0, 0); p.wait(5); shutil.rmtree(prof); print('failed', bad); sys.exit(bad != 0)
