# The installer on throwaway folders; no SAI2 is started. $env:SAI2_EXE: full path of a sai2.exe to copy.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot; $t = Join-Path $env:TEMP ("sai2 安装测试 " + [guid]::NewGuid().ToString('N').Substring(0, 6)); $pkg = "$t\包"; $bad = 0
New-Item -ItemType Directory $pkg, "$t\SAI 2", "$t\other" | Out-Null
Copy-Item "$root\installer\*" $pkg; Copy-Item "$root\build\mscms.dll" $pkg; foreach ($d in 'SAI 2', 'other') { Copy-Item -LiteralPath $env:SAI2_EXE "$t\$d\sai2.exe" }
$b = [IO.File]::ReadAllBytes("$t\other\sai2.exe"); $b[5000] = $b[5000] -bxor 1; [IO.File]::WriteAllBytes("$t\other\sai2.exe", $b)
function Run($a, $d) { $o = & powershell -NoProfile -ExecutionPolicy Bypass -File "$pkg\install.ps1" -Action $a -SaiDir $d; $script:code = $LASTEXITCODE; $o -join "`n" }
function Snap($d) { (Get-ChildItem $d -Recurse -File | ForEach-Object { $_.FullName + (Get-FileHash -LiteralPath $_.FullName).Hash + $_.LastWriteTimeUtc.Ticks }) -join '|' }
function Check($n, $ok) { if (-not $ok) { $script:bad++ }; Write-Output ($(if ($ok) { 'ok   ' } else { 'FAIL ' }) + $n) }
$before = Snap "$t\SAI 2"
$o = Run install "$t\SAI 2"; Check 'installs' ($code -eq 0 -and $o.Contains('安装完成') -and (Test-Path "$t\SAI 2\mscms.dll"))
$o = Run install "$t\SAI 2"; Check 'installs over itself' ($code -eq 0)
$o = Run uninstall "$t\SAI 2"; Check 'uninstall leaves the folder exactly as before' ($code -eq 0 -and $o.Contains('已卸载') -and (Snap "$t\SAI 2") -eq $before)
$o = Run uninstall "$t\SAI 2"; Check 'uninstall twice is harmless' ($code -eq 0 -and (Snap "$t\SAI 2") -eq $before)
$b4 = Snap "$t\other"; $o = Run install "$t\other"; Check 'unknown version refused, nothing written' ($code -eq 1 -and $o.Contains('还没适配') -and (Snap "$t\other") -eq $b4)
Copy-Item "$env:SystemRoot\System32\mscms.dll" "$t\SAI 2\mscms.dll"; $f = Snap "$t\SAI 2"
$o = Run install "$t\SAI 2"; Check 'foreign mscms.dll is not replaced' ($code -eq 1 -and (Snap "$t\SAI 2") -eq $f)
$o = Run uninstall "$t\SAI 2"; Check 'foreign mscms.dll is not deleted' ((Snap "$t\SAI 2") -eq $f)
Remove-Item $t -Recurse -Force; Write-Output "failed $bad"; exit $bad
