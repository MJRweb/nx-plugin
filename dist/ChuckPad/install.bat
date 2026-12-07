@echo off
chcp 65001 >nul
setlocal
echo ========================================
echo  ChuckPad 夹持位 - 安装
echo ========================================
echo.
set /p DEST=请输入安装路径（例如 D:\NXUSER）:
if "%DEST%"=="" goto :eof
echo.
echo 复制文件到 %DEST% ...
if not exist "%DEST%\startup" mkdir "%DEST%\startup"
if not exist "%DEST%\application" mkdir "%DEST%\application"
xcopy /E /Y /I "%~dp0startup" "%DEST%\startup\" >nul
xcopy /E /Y /I "%~dp0application" "%DEST%\application\" >nul
copy /Y "%~dp0README.md" "%DEST%\README.md" >nul
echo 完成。
echo.
echo 下一步（必须手动做一次）：
echo   1. 编辑 %UGII_BASE_DIR%\UGII\menus\custom_dirs.dat
echo   2. 去掉只读属性，末尾加一行： %DEST%
echo   3. 重启 NX，菜单栏会出现 NXUSER 标签页
echo.
pause