# SAI2 主题配色插件 安装 / 卸载。只用 Windows 自带的 PowerShell。
# 做法参考 SAI2-RefBoard（MIT，(c) 2026 lebepoho-design）。
param([ValidateSet('install', 'uninstall')][string]$Action = 'install', [string]$SaiDir)
$ErrorActionPreference = 'Stop'
$Plugin = 'mscms.dll'       # sai2.exe 本来就会加载这个名字，Windows 先找程序自己的文件夹
$Supported = @{ '99D16238F72F411A704A4A744770A3487D36A35A8F7230ADE030312C00DC1D65' = '2026.10.19（汉化）' }
function Say($t) { Write-Host $t }
function Stop-With($t) { Write-Host ''; Write-Host "没有完成：$t" -ForegroundColor Red; exit 1 }
function Hash($p) { (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash }
function Is-Ours($p) { [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($p)).Contains('sai2_theme_plugin') }
function Find-Sai {
    if ($SaiDir) { return $SaiDir }
    if (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'sai2.exe')) { return $PSScriptRoot }
    foreach ($c in @("$env:ProgramFiles\PaintTool SAI Ver2", 'C:\PaintTool SAI Ver2', 'D:\PaintTool SAI Ver2')) {
        if (Test-Path -LiteralPath (Join-Path $c 'sai2.exe')) { return $c }
    }
    Add-Type -AssemblyName System.Windows.Forms
    $d = New-Object System.Windows.Forms.FolderBrowserDialog
    $d.Description = '请选择 SAI2 所在的文件夹（里面有 sai2.exe）'
    if ($d.ShowDialog() -ne 'OK') { Stop-With '没有选择文件夹。' }
    return $d.SelectedPath
}
$dir = Find-Sai
$exe = Join-Path $dir 'sai2.exe'
if (-not (Test-Path -LiteralPath $exe)) { Stop-With "这个文件夹里没有 sai2.exe：$dir" }
Say "SAI2 文件夹：$dir"
$full = (Resolve-Path -LiteralPath $exe).Path
if (Get-Process sai2 -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $full }) { Stop-With 'SAI2 正在运行。请先保存作品、关闭 SAI2，再运行一次。' }
$target = Join-Path $dir $Plugin
if ($Action -eq 'install') {
    $src = Join-Path $PSScriptRoot $Plugin
    if (-not (Test-Path -LiteralPath $src)) { Stop-With "安装文件夹里缺少 $Plugin。" }
    if (-not $Supported.ContainsKey((Hash $exe))) { Stop-With "这个 SAI2 版本还没适配，没有改动任何文件。（支持：$($Supported.Values -join '、')）" }
    if ((Test-Path -LiteralPath $target) -and -not (Is-Ours $target)) { Stop-With "SAI2 文件夹里已经有别的 $Plugin，不是本插件的。没有改动任何文件。" }
    Copy-Item -LiteralPath $src $target -Force
    if ((Hash $target) -ne (Hash $src)) { Stop-With '复制后的文件不对，请再运行一次。' }
    Say ''
    Say '安装完成。打开 SAI2，点菜单那一行右边的「主题配色」。'
    Say '如果 SAI2 出问题：按住 Shift 再打开它，插件就完全不加载。'
} else {
    if (-not (Test-Path -LiteralPath $target)) { Say '这个 SAI2 里没有装本插件。' }
    elseif (Is-Ours $target) { Remove-Item -LiteralPath $target -Force; Say '已卸载，SAI2 和原来一样了。' }
    else { Say "$Plugin 不是本插件的，没有删除。" }
    Say "你保存的配色还留着，不需要的话可以删掉这个文件夹：$env:LOCALAPPDATA\SAI2-Theme-Plugin"
}
