"""Every function of the system mscms.dll must be reachable through ours and be the very same one."""
import ctypes as C, pefile, sys
k = C.WinDLL('kernel32'); k.LoadLibraryW.restype = C.c_void_p; k.GetProcAddress.restype = C.c_void_p; k.GetProcAddress.argtypes = [C.c_void_p, C.c_void_p]
import os
ours = k.LoadLibraryW(os.path.abspath('build/mscms.dll')); real = k.LoadLibraryW(r'C:\Windows\System32\mscms.dll')
assert ours and real and ours != real
pe = pefile.PE(r'C:\Windows\System32\mscms.dll', fast_load=True); pe.parse_data_directories([0]); bad = 0; n = 0
for e in pe.DIRECTORY_ENTRY_EXPORT.symbols:
    b = C.create_string_buffer(e.name); n += 1
    a, r, o = k.GetProcAddress(ours, C.addressof(b)), k.GetProcAddress(real, C.addressof(b)), k.GetProcAddress(ours, e.ordinal)
    if not a or a != r or o != r: bad += 1; print('differs', e.name, e.ordinal)
print('proxy', n, 'functions, bad', bad); sys.exit(bad != 0)
