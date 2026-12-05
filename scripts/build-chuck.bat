@echo off
REM Build nx_chuck.dll — 夹持凸台生成器（矩形 / 燕尾）
REM 依赖环境变量 NX_HOME 和 VS_HOME，见 README
setlocal
if not defined NX_HOME ( echo [FAIL] NX_HOME not set & exit /b 1 )
if not defined VS_HOME ( echo [FAIL] VS_HOME not set & exit /b 1 )
set "OUT=%~dp0..\build"
if not exist "%OUT%" mkdir "%OUT%"
call "%VS_HOME%\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /std:c++17 /utf-8 /EHsc /MD /W3 /O2 /LD ^
   /I"%NX_HOME%\UGOPEN" /I"%NX_HOME%\UGOPEN\NXOpen" ^
   "%~dp0..\src\chuck_pad\nx_chuck.cpp" ^
   /link /OUT:"%OUT%\nx_chuck.dll" ^
   /LIBPATH:"%NX_HOME%\UGOPEN" ^
   libnxopencpp.lib libnxopencpp_features.lib libnxopencpp_geometricutilities.lib libufun.lib ^
   /MACHINE:X64
if errorlevel 1 ( echo [FAIL] build failed & exit /b 1 )
echo [OK] built: %OUT%\nx_chuck.dll
endlocal