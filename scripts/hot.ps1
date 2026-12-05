# 热加载构建：自动递增版本号编译 x_chuck_uiNN.dll，不碰正在运行的 NX
# 用法:  powershell -File scripts\hot.ps1
$ErrorActionPreference = "Continue"
$root = "D:\jsj\wendang\deepseek-harness\default-workspace\nx-plugin"
$env:NX_HOME = "D:\rj\ug2312"
$env:VS_HOME = "D:\rj\visualstudio"

# 找现有最大编号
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
    "编译失败："
    $log | Select-String 'error ' | Select-Object -First 10 | ForEach-Object { "  " + $_.Line }
    exit 1
}

# dlx 也一起部署（NX 每次打开对话框会重读，不需要重启）
$dlx = Join-Path $root "dlg\ChuckPad.dlx"
Copy-Item $dlx "D:\rj\ug2312\NXBIN\ChuckPad.dlx" -Force -EA SilentlyContinue
Copy-Item $dlx (Join-Path $root "application\ChuckPad.dlx") -Force -EA SilentlyContinue
Copy-Item $dlx (Join-Path $root "build\ChuckPad.dlx") -Force -EA SilentlyContinue

"编译成功: $outName"
"在 NX 里 Ctrl+U 加载:"
"  $outPath"
"dlx 已同步部署（开对话框即生效）"