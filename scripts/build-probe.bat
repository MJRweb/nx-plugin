@echo off
REM Build the NX 2312 C++ smoke probe.
REM
REM Requires two environment variables:
REM   NX_HOME  - your NX installation root (must contain UGOPEN\ and NXBIN\)
REM              example: setx NX_HOME "D:\Siemens\NX2312"
REM   VS_HOME  - your Visual Studio root (must contain VC\Auxiliary\Build\vcvars64.bat)
REM              example: setx VS_HOME "C:\Program Files\Microsoft Visual Studio\2022\Community"
REM
REM Build flags:
REM   /MD   NX uses the dynamic CRT; /MDd will fail to link
REM   /LD   produce a DLL (DllMain is generated automatically)
setlocal

if not defined NX_HOME (
  echo [FAIL] NX_HOME is not set.  Example: setx NX_HOME "D:\Siemens\NX2312"
  exit /b 1
)
if not defined VS_HOME (
  echo [FAIL] VS_HOME is not set.  Example: setx VS_HOME "C:\Program Files\Microsoft Visual Studio\2022\Community"
  exit /b 1
)
if not exist "%NX_HOME%\UGOPEN\libnxopencpp.lib" (
  echo [FAIL] NX_HOME does not look like an NX install: %NX_HOME%
  echo        expected %NX_HOME%\UGOPEN\libnxopencpp.lib
  exit /b 1
)

set "OUT=%~dp0..\build"
if not exist "%OUT%" mkdir "%OUT%"

call "%VS_HOME%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 (
  echo [FAIL] vcvars64.bat not found under VS_HOME
  exit /b 1
)

cl /nologo /std:c++17 /EHsc /MD /W3 /O2 /LD ^
   /I"%NX_HOME%\UGOPEN" /I"%NX_HOME%\UGOPEN\NXOpen" /I"%NX_HOME%\UGOPENPP" ^
   "%~dp0..\src\probe\nx_probe.cpp" ^
   /link /OUT:"%OUT%\nx_probe.dll" ^
   /LIBPATH:"%NX_HOME%\UGOPEN" ^
   libnxopencpp.lib libufun.lib ^
   /MACHINE:X64

if errorlevel 1 (
  echo.
  echo [FAIL] compile or link failed
  exit /b 1
)

echo.
echo [ OK ] built: %OUT%\nx_probe.dll
endlocal
