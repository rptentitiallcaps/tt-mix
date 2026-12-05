@echo off
chcp 65001 >nul
setlocal
:: Tu dong xin quyen Administrator (UAC) de cai vao C:\Program Files\Common Files\VST3
net session >nul 2>&1
if %errorlevel% neq 0 (
    powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b
)

set "SRC=%~dp0"
set "DST=C:\Program Files\Common Files\VST3"
if not exist "%DST%" mkdir "%DST%"

for /f %%i in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd_HHmmss"') do set "TS=%%i"
set "BAK=%DST%\Backup_BepAnhTrung_%TS%"

echo ==================================================
echo   CAI DAT BEP ANH TRUNG 1 & 2 (VST3)
echo ==================================================

if exist "%DST%\Bep Anh Trung.vst3" (
    mkdir "%BAK%" >nul 2>&1
    xcopy /E /I /Y /Q "%DST%\Bep Anh Trung.vst3" "%BAK%\Bep Anh Trung.vst3" >nul
    rmdir /S /Q "%DST%\Bep Anh Trung.vst3"
)
if exist "%DST%\Bep Anh Trung 2.vst3" (
    mkdir "%BAK%" >nul 2>&1
    xcopy /E /I /Y /Q "%DST%\Bep Anh Trung 2.vst3" "%BAK%\Bep Anh Trung 2.vst3" >nul
    rmdir /S /Q "%DST%\Bep Anh Trung 2.vst3"
)

if exist "%SRC%Bep Anh Trung.vst3" (
    xcopy /E /I /Y /Q "%SRC%Bep Anh Trung.vst3" "%DST%\Bep Anh Trung.vst3" >nul
    echo [OK] Da cai: Bep Anh Trung.vst3
) else (
    echo [!] Khong tim thay Bep Anh Trung.vst3 cung thu muc!
)

if exist "%SRC%Bep Anh Trung 2.vst3" (
    xcopy /E /I /Y /Q "%SRC%Bep Anh Trung 2.vst3" "%DST%\Bep Anh Trung 2.vst3" >nul
    echo [OK] Da cai: Bep Anh Trung 2.vst3
) else (
    echo [!] Khong tim thay Bep Anh Trung 2.vst3 cung thu muc!
)

if exist "%BAK%" echo [OK] Ban cu da sao luu tai: %BAK%
echo.
echo Hoan tat! Hay mo FL Studio / Studio One va Rescan Plugins.
pause
