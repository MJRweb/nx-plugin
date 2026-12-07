@echo off
chcp 65001 >nul
set NX_HOME=D:\rj\ug2312
set NXUSER=D:\NXUSER

echo 关闭 NX...
taskkill /IM ugraf.exe /F >nul 2>&1
timeout /t 3 /nobreak >nul

echo 清日志...
del /Q D:\chuckpad_starter.log >nul 2>&1

echo 启动 NX...
set UGII_USER_DIR=%NXUSER%
start "" "%NX_HOME%\NXBIN\ugraf.exe"

echo.
echo 已启动。约 30 秒后看菜单栏最右侧是否有 Chuck Pad