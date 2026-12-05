@echo off
REM Build nx_chuck_pad.dll — the chuck-pad (夹持凸台) generator.
REM /utf-8 : the sources contain UTF-8 comments; without it MSVC reads them as GBK and breaks.
setlocal

if not defined NX_HOME (
  echo [FAIL] NX_HOME is not set.  Example: setx NX_HOME "D:\Siemens\NX2312"
  exit /b 1
)
if not defined VS_HOME (
  echo [FAIL] VS_HOME is not set.  Example: setx VS_HOME "C:\Program Files\Microsoft Visual Studio\2022\Community"
  exit /b 1
)

set "OUT=%~dp0..\build"
if not exist "%OUT%" mkdir "%OUT%"

call "%VS_HOME%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 (
  echo [FAIL] vcvars64.bat missing
  exit /b 1
)

cl /nologo /std:c++17 /utf-8 /EHsc /MD /W3 /O2 /LD ^
   /I"%NX_HOME%\UGOPEN" /I"%NX_HOME%\UGOPEN\NXOpen" ^
   "%~dp0..\src\chuck_pad\nx_chuck_pad.cpp" ^
   /link /OUT:"%OUT%\nx_chuck_pad.dll" ^
   /LIBPATH:"%NX_HOME%\UGOPEN" ^
   libnxopencpp.lib libnxopencpp_features.lib libnxopencpp_geometricutilities.lib libufun.lib ^
   /MACHINE:X64

if errorlevel 1 goto failed

echo.
echo [ OK ] built: %OUT%\nx_chuck_pad.dll
endlocal
exit /b 0

:failed
echo.
echo [FAIL] compile or link failed
endlocal
exit /b 1
