@echo off
setlocal enabledelayedexpansion
set NX_HOME=D:\rj\ug2312
set VS_HOME=D:\rj\vssdo
set ROOT=D:\jsj\wendang\deepseek-harness\default-workspace\nx-plugin
set NAME=nx_chuck_h%RANDOM%.dll

call "%VS_HOME%\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /std:c++17 /utf-8 /EHsc /MD /W3 /O2 /LD /I"%NX_HOME%\UGOPEN" /I"%NX_HOME%\UGOPEN\NXOpen" "%ROOT%\src\chuck_pad\nx_chuck_ui.cpp" /link /OUT:"%ROOT%\build\%NAME%" /LIBPATH:"%NX_HOME%\UGOPEN" libnxopencpp.lib libnxopencpp_features.lib libnxopencpp_geometricutilities.lib libnxopenuicpp.lib libufun.lib libugopenint.lib user32.lib /MACHINE:X64
if errorlevel 1 (
  echo [FAIL]
  exit /b 1
)

copy /Y "%ROOT%\dlg\ChuckPad.dlx" "%ROOT%\application\ChuckPad.dlx" >nul 2>&1
copy /Y "%ROOT%\dlg\ChuckPad.dlx" "%ROOT%\build\ChuckPad.dlx" >nul 2>&1

echo.
echo ==== OK: %NAME% ====
echo NX Ctrl+U then: %ROOT%\build\%NAME%
echo dlx synced, reopen dialog to apply
copy /Y "%ROOT%\dlg\ChuckPad.dlx" "D:\NXUSER\application\ChuckPad.dlx" >nul 2>&1
