"""Development only: load a build into the SAI2 the user has open, drive it, take pictures.
Nothing is written to the SAI2 folder; unloading or closing SAI2 removes everything."""
import ctypes as C, ctypes.wintypes as W, os, shutil, struct, sys, time
from PIL import Image
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.environ.get('SAI2_EXE', '')       # full path of the sai2.exe you test with
k = C.WinDLL('kernel32', use_last_error=True); u = C.WinDLL('user32', use_last_error=True); g = C.WinDLL('gdi32'); ps = C.WinDLL('psapi')
u.SetProcessDpiAwarenessContext(C.c_void_p(-4))
for f in (k.OpenProcess, k.LoadLibraryW, u.FindWindowExW, u.SetWindowsHookExW, u.GetWindowDC, g.CreateCompatibleDC, g.CreateCompatibleBitmap, u.GetWindow): f.restype = C.c_void_p
k.GetProcAddress.restype = C.c_void_p; k.GetProcAddress.argtypes = [C.c_void_p, C.c_char_p]
u.SendMessageTimeoutW.argtypes = [C.c_void_p, W.UINT, C.c_void_p, C.c_void_p, W.UINT, W.UINT, C.c_void_p]

def windows(pid=None, visible=True):
    out = []
    @C.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def f(h, _):
        p = W.DWORD(); u.GetWindowThreadProcessId(h, C.byref(p))
        if (pid is None or p.value == pid) and (u.IsWindowVisible(h) or not visible):
            c = C.create_unicode_buffer(64); t = C.create_unicode_buffer(200); u.GetClassNameW(h, c, 64); u.GetWindowTextW(h, t, 200)
            r = W.RECT(); u.GetWindowRect(h, C.byref(r)); out.append((h, c.value, t.value, (r.left, r.top, r.right, r.bottom), p.value))
        return True
    u.EnumWindows(f, 0); return out

def exe_of(pid):
    h = k.OpenProcess(0x1000, False, pid); b = C.create_unicode_buffer(600); n = W.DWORD(600)
    k.QueryFullProcessImageNameW(C.c_void_p(h), 0, b, C.byref(n)); k.CloseHandle(C.c_void_p(h)); return b.value

def main():
    for w in windows():
        if w[1] == 'sflRootWindow' and u.GetWindowLongW(W.HWND(w[0]), -16) & 0x10000 and not u.GetWindow(W.HWND(w[0]), 4) and exe_of(w[4]).lower() == EXE.lower(): return w
    sys.exit('SAI2 is not open')

def dev_window(): return u.FindWindowExW(C.c_void_p(-3), None, 'Sai2ThemePluginDev', None)

def send(cmd, data=b'', timeout=20000):
    h = dev_window()
    if not h: sys.exit('plugin is not loaded')
    b = C.create_string_buffer(data, max(1, len(data)))
    class CDS(C.Structure): _fields_ = [('d', C.c_size_t), ('n', W.DWORD), ('p', C.c_void_p)]
    c = CDS(cmd, len(data), C.addressof(b)); r = C.c_size_t()
    ok = u.SendMessageTimeoutW(h, 0x4a, None, C.addressof(c), 2, timeout, C.addressof(r))
    return bool(ok) and r.value

def load(dll):
    m = main(); tid = u.GetWindowThreadProcessId(W.HWND(m[0]), None)
    d = k.LoadLibraryW(dll); assert d, C.get_last_error()
    p = k.GetProcAddress(d, b'sai2_dev_hook'); assert p
    hook = u.SetWindowsHookExW(3, C.c_void_p(p), C.c_void_p(d), tid); assert hook, C.get_last_error()
    u.PostMessageW(W.HWND(m[0]), 0, 0, 0)
    for _ in range(60):
        time.sleep(.1)
        if dev_window(): break
    u.UnhookWindowsHookEx(C.c_void_p(hook)); return bool(dev_window())

def shot(h, fn=None):
    r = W.RECT(); u.GetWindowRect(W.HWND(h), C.byref(r)); w, hh = r.right - r.left, r.bottom - r.top
    d = u.GetWindowDC(W.HWND(h)); m = g.CreateCompatibleDC(C.c_void_p(d)); b = g.CreateCompatibleBitmap(C.c_void_p(d), w, hh); g.SelectObject(C.c_void_p(m), C.c_void_p(b))
    u.PrintWindow(W.HWND(h), C.c_void_p(m), 2)
    bi = struct.pack('<IiiHHIIiiII', 40, w, -hh, 1, 32, 0, 0, 0, 0, 0, 0); buf = C.create_string_buffer(w * hh * 4)
    g.GetDIBits(C.c_void_p(m), C.c_void_p(b), 0, hh, buf, bi, 0)
    im = Image.frombuffer('RGBA', (w, hh), buf, 'raw', 'BGRA', 0, 1).convert('RGB')
    g.DeleteObject(C.c_void_p(b)); g.DeleteDC(C.c_void_p(m)); u.ReleaseDC(W.HWND(h), C.c_void_p(d))
    if fn: im.save(fn)
    return im

def memory(pid):
    class P(C.Structure): _fields_ = [('cb', W.DWORD), ('pf', W.DWORD)] + [('v%d' % i, C.c_size_t) for i in range(9)]
    h = k.OpenProcess(0x1010, False, pid); m = P(); m.cb = C.sizeof(m); ps.GetProcessMemoryInfo(C.c_void_p(h), C.byref(m), m.cb); k.CloseHandle(C.c_void_p(h)); return m.v8 >> 10

def table(which):   # 0 light, 1 dark: the official tables, from the file
    import pefile
    img = pefile.PE(EXE, fast_load=True); return list(struct.unpack('<306I', img.get_data((0x469470, 0x468fa0)[which], 1224)))
def pack(t): return struct.pack('<306I', *t)
