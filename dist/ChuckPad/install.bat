@echo off
chcp 65001 >nul
echo ========================================
echo  ChuckPad 安装
echo ========================================
echo.
set /p TARGET=请输入安装路径（例如 D:\NXPlugins\ChuckPad）: 
if "%TARGET%"=="" (
  echo 路径为空，退出
  pause
  exit /b 1
)
if not exist "%TARGET%" mkdir "%TARGET%"
xcopy /E /I /Y "%~dp0application" "%TARGET%\application\" >nul
copy /Y "%~dp0ChuckPad.dll" "%TARGET%\" >nul
copy /Y "%~dp0README.md" "%TARGET%\" >nul
echo.
setx UGII_USER_DIR "%TARGET%"
echo.
echo ========================================
echo  安装完成
echo  安装目录: %TARGET%
echo  环境变量 UGII_USER_DIR 已设置
echo.
echo  下一步：
echo   1. 重启 NX
echo   2. NX 里 Ctrl+U 加载 %TARGET%\ChuckPad.dll
echo ========================================
pause