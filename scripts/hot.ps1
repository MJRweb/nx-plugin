# 鐑姞杞芥瀯寤猴細鑷姩閫掑鐗堟湰鍙风紪璇?x_chuck_uiNN.dll锛屼笉纰版鍦ㄨ繍琛岀殑 NX
# 鐢ㄦ硶:  powershell -File scripts\hot.ps1
$ErrorActionPreference = "Continue"
$root = "D:\jsj\wendang\deepseek-harness\default-workspace\nx-plugin"
$env:NX_HOME = "D:\rj\ug2312"
$env:VS_HOME = "D:\rj\vssdo"

# 鎵剧幇鏈夋渶澶х紪鍙?
$max = 0
Get-ChildItem (Join-Path $root "build") -Filter "nx_chuck_ui*.dll" -EA SilentlyContinue | ForEach-Object {
    if ($_.BaseName -match 'nx_chuck_ui(\d+)$') {
        $n = [int]$Matches[1]
        if ($n -gt $max) { $max = $n }
    }
}
$next = $max + 1
$outName = "nx_chuck_ui$next.dll"
$outPath = Join-Path $root "build\$outName"

$bat = @"
@echo off
call "%VS_HOME%\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /std:c++17 /utf-8 /EHsc /MD /W3 /O2 /LD ^
   /I"%NX_HOME%\UGOPEN" /I"%NX_HOME%\UGOPEN\NXOpen" ^
   "$root\src\chuck_pad\nx_chuck_ui.cpp" ^
   /link /OUT:"$outPath" ^
   /LIBPATH:"%NX_HOME%\UGOPEN" ^
   libnxopencpp.lib libnxopencpp_features.lib libnxopencpp_geometricutilities.lib libnxopenuicpp.lib libufun.lib libugopenint.lib ^
   /MACHINE:X64
"@
$tmp = Join-Path $root "bui_hot.bat"
[System.IO.File]::WriteAllText($tmp, $bat, (New-Object System.Text.UTF8Encoding($false)))
$log = cmd /c "`"$tmp`" 2>&1"
Remove-Item $tmp -Force -EA SilentlyContinue

if ($log -match 'error ') {
    "缂栬瘧澶辫触锛?
    $log | Select-String 'error ' | Select-Object -First 10 | ForEach-Object { "  " + $_.Line }
    exit 1
}

# dlx 涔熶竴璧烽儴缃诧紙NX 姣忔鎵撳紑瀵硅瘽妗嗕細閲嶈锛屼笉闇€瑕侀噸鍚級
$dlx = Join-Path $root "dlg\ChuckPad.dlx"
Copy-Item $dlx "D:\rj\ug2312\NXBIN\ChuckPad.dlx" -Force -EA SilentlyContinue
Copy-Item $dlx (Join-Path $root "application\ChuckPad.dlx") -Force -EA SilentlyContinue
Copy-Item $dlx (Join-Path $root "build\ChuckPad.dlx") -Force -EA SilentlyContinue

"缂栬瘧鎴愬姛: $outName"
"鍦?NX 閲?Ctrl+U 鍔犺浇:"
"  $outPath"
"dlx 宸插悓姝ラ儴缃诧紙寮€瀵硅瘽妗嗗嵆鐢熸晥锛?