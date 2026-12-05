@echo off
REM Build the NX 2312 C++ smoke probe.
REM  - MSVC 14.44 (VS2022 v143) , x64
REM  - /MD  : NX is built against the dynamic CRT; /MDd would fail to link
REM  - headers : UGOPEN + UGOPEN\NXOpen + UGOPENPP
REM  - libs    : libnxopencpp (JA) + libufun (UF)
setlocal

set "NX=D:\rj\ug2312"
set "VS=D:\rj\visualstudio"
set "OUT=%~dp0..\build"

if not exist "%OUT%" mkdir "%OUT%"

call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 (
  echo [FAIL] vcvars64.bat not found
  exit /b 1
)

cl /nologo /std:c++17 /EHsc /MD /W3 /O2 /LD ^
   /I"%NX%\UGOPEN" /I"%NX%\UGOPEN\NXOpen" /I"%NX%\UGOPENPP" ^
   "%~dp0..\src\probe\nx_probe.cpp" ^
   /link /OUT:"%OUT%\nx_probe.dll" ^
   /LIBPATH:"%NX%\UGOPEN" ^
   libnxopencpp.lib libufun.lib ^
   /MACHINE:X64

if errorlevel 1 (
  echo.
  echo [FAIL] compile or link failed
  exit /b 1
)

echo.
echo [ OK ] built: %OUT%\nx_probe.dll
dir /b "%OUT%\nx_probe.*"
endlocal
