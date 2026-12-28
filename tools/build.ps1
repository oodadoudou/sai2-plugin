# test: core tests. dev: DLL with the command window. demo, tools, sculpt, flip: the windows alone. ui: pictures of every menu and window, made on a desktop nobody sees. release: what gets installed.
param([ValidateSet('test', 'dev', 'demo', 'tools', 'sculpt', 'flip', 'goods', 'ui', 'release')][string]$What = 'test', [string]$Out)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$env:ZIG_GLOBAL_CACHE_DIR = "$root\.cache\g"; $env:ZIG_LOCAL_CACHE_DIR = "$root\.cache\l"
$zig = "$root\.devtools\zig\zig.exe"
$common = '-std=c++17', '-target', 'x86_64-windows-gnu', '-O2', '-Wall', '-s'
New-Item -ItemType Directory -Force "$root\build" | Out-Null
$src = (Get-ChildItem "$root\src\*.cpp", "$root\src\core\*.cpp").FullName
$ui = "$root\src\tools_ui.cpp", "$root\src\icon.cpp", "$root\src\tip.cpp", "$root\src\board.cpp"
$libs = '-luser32', '-lgdi32', '-lgdiplus', '-lcomdlg32', '-lshell32', '-lole32', '-lcomctl32', '-ldwmapi'
switch ($What) {
    'test' {
        & $zig c++ @common -o "$root\build\core_test.exe" "$root\tests\core_test.cpp" "$root\src\core\theme.cpp" "$root\src\sai.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\color_test.exe" "$root\tests\color_test.cpp" "$root\src\core\color.cpp" "$root\src\core\pigment.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\filter_test.exe" "$root\tests\filter_test.cpp" "$root\src\core\filters.cpp" "$root\src\core\lut.cpp" "$root\src\core\color.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\area_test.exe" "$root\tests\area_test.cpp" "$root\src\core\area.cpp" "$root\src\core\filters.cpp" "$root\src\core\lut.cpp" "$root\src\core\liquify.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\liquify_test.exe" "$root\tests\liquify_test.cpp" "$root\src\core\liquify.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\frame_test.exe" "$root\tests\frame_test.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\diary_test.exe" "$root\tests\diary_test.cpp" "$root\src\core\diary.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\box_test.exe" "$root\tests\box_test.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\tag_test.exe" "$root\tests\tag_test.cpp" "$root\src\core\tag.cpp" "$root\src\core\area.cpp" "$root\src\core\filters.cpp" "$root\src\core\lut.cpp" "$root\src\core\liquify.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\patch_test.exe" "$root\tests\patch_test.cpp" "$root\src\patch.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\lut_test.exe" "$root\tests\lut_test.cpp" "$root\src\core\lut.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\action_test.exe" "$root\tests\action_test.cpp" "$root\src\core\action.cpp" "$root\src\core\area.cpp" "$root\src\core\filters.cpp" "$root\src\core\lut.cpp" "$root\src\core\liquify.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\reel_test.exe" "$root\tests\reel_test.cpp" "$root\src\core\reel.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\movie_test.exe" "$root\tests\movie_test.cpp" "$root\src\movie.cpp" "$root\src\core\reel.cpp" -lgdiplus -lole32 -lmfplat -lmfreadwrite -lmfuuid -luser32; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\brush_test.exe" "$root\tests\brush_test.cpp" "$root\src\core\brushes.cpp" "$root\src\core\pack.cpp" "$root\src\core\toolbox.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\goods_test.exe" "$root\tests\goods_test.cpp" "$root\src\core\goods.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\extras_test.exe" "$root\tests\extras_test.cpp" "$root\src\core\gif.cpp" "$root\src\core\palette.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\clay_test.exe" "$root\tests\clay_test.cpp" "$root\src\core\clay.cpp" "$root\src\core\clay_mesh.cpp" "$root\src\core\clay_move.cpp" "$root\src\core\face.cpp" "$root\src\core\model_in.cpp"; if ($LASTEXITCODE) { exit 1 }
        & $zig c++ @common -o "$root\build\film_test.exe" "$root\tests\film_test.cpp" "$root\src\core\film.cpp"; if ($LASTEXITCODE) { exit 1 }
        $bad = 0; foreach ($t in 'core_test', 'color_test', 'filter_test', 'area_test', 'liquify_test', 'frame_test', 'diary_test', 'box_test', 'lut_test', 'tag_test', 'patch_test', 'action_test', 'reel_test', 'movie_test', 'brush_test', 'goods_test', 'extras_test', 'clay_test', 'film_test') { & "$root\build\$t.exe"; $bad += $LASTEXITCODE }; exit $bad
    }
    'dev' { if (-not $Out) { $Out = "$root\build\dev.dll" }; & $zig c++ @common -DPLUGIN_DEV -shared -o $Out @src @libs }
    'demo' { & $zig c++ @common -DPANEL_DEMO -municode -o "$root\build\panel_demo.exe" "$root\tests\panel_demo.cpp" $ui "$root\src\panel.cpp" "$root\src\store.cpp" "$root\src\core\theme.cpp" @libs }
    'tools' { & $zig c++ @common -DPANEL_DEMO -municode -o "$root\build\tools_demo.exe" "$root\tests\tools_demo.cpp" "$root\src\picker.cpp" "$root\src\gray.cpp" $ui "$root\src\store.cpp" "$root\src\core\theme.cpp" "$root\src\core\color.cpp" "$root\src\core\pigment.cpp" @libs }
    'sculpt' { & $zig c++ @common -DPLUGIN_DEV -municode -o "$root\build\sculpt_demo.exe" "$root\tests\sculpt_demo.cpp" "$root\src\sculpt_ui.cpp" "$root\src\onto.cpp" "$root\src\stage.cpp" "$root\src\win.cpp" "$root\src\form.cpp" $ui "$root\src\store.cpp" (Get-ChildItem "$root\src\core\*.cpp").FullName @libs }
    'goods' { & $zig c++ @common -DPLUGIN_DEV -municode -o "$root\build\goods_demo.exe" "$root\tests\goods_demo.cpp" ($src | Where-Object { $_ -notmatch '\\src\\(main|filters|bridge|cels)\.cpp$' }) @libs }
    'flip' { & $zig c++ @common -DPLUGIN_DEV -municode -o "$root\build\flip_demo.exe" "$root\tests\flip_demo.cpp" ($src | Where-Object { $_ -notmatch '\\src\\(main|filters|bridge|cels)\.cpp$' }) @libs }
    'ui' { & $zig c++ @common -DPLUGIN_DEV -municode -o "$root\build\ui_demo.exe" "$root\tests\ui_demo.cpp" ($src | Where-Object { $_ -notmatch '\\src\\(main|filters|bridge|snap)\.cpp$' }) @libs }
    'release' { & $zig c++ @common -shared -o "$root\build\mscms.dll" @src "$root\src\mscms.def" @libs }
}
exit $LASTEXITCODE
