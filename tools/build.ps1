# test: core tests. dev: DLL with the command window. demo: the panel alone. release: what gets installed.
param([ValidateSet('test', 'dev', 'demo', 'release')][string]$What = 'test', [string]$Out)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$env:ZIG_GLOBAL_CACHE_DIR = "$root\.cache\g"; $env:ZIG_LOCAL_CACHE_DIR = "$root\.cache\l"
$zig = "$root\.devtools\zig\zig.exe"
$common = '-std=c++17', '-target', 'x86_64-windows-gnu', '-O2', '-Wall', '-s'
New-Item -ItemType Directory -Force "$root\build" | Out-Null
$src = (Get-ChildItem "$root\src\*.cpp", "$root\src\core\*.cpp").FullName
$libs = '-luser32', '-lgdi32', '-lgdiplus', '-lcomdlg32', '-lshell32', '-lole32', '-lcomctl32', '-ldwmapi'
switch ($What) {
    'test' { & $zig c++ @common -o "$root\build\core_test.exe" "$root\tests\core_test.cpp" "$root\src\core\theme.cpp" "$root\src\sai.cpp"; if ($LASTEXITCODE) { exit 1 }; & "$root\build\core_test.exe"; exit $LASTEXITCODE }
    'dev' { if (-not $Out) { $Out = "$root\build\dev.dll" }; & $zig c++ @common -DPLUGIN_DEV -shared -o $Out @src @libs }
    'demo' { & $zig c++ @common -DPANEL_DEMO -municode -o "$root\build\panel_demo.exe" "$root\tests\panel_demo.cpp" "$root\src\panel.cpp" "$root\src\store.cpp" "$root\src\core\theme.cpp" @libs }
    'release' { & $zig c++ @common -shared -o "$root\build\mscms.dll" @src "$root\src\mscms.def" @libs }
}
exit $LASTEXITCODE
