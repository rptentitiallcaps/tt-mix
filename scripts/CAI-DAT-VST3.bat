@echo off
chcp 65001 >nul
setlocal EnableDelayedExpansion

echo ==============================================================
echo   CAI DAT 1-CLICK BEP ANH TRUNG 1 ^& 2 (VST3 + STANDALONE)
echo ==============================================================
echo.

:: Tu dong xin quyen Administrator neu chua co
net session >nul 2>&1
if %errorlevel% neq 0 (
    echo Dang yeu cau quyen Administrator de cai VST3...
    powershell -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b
)

set "SRC=%~dp0"
set "VST3_DST=C:\Program Files\Common Files\VST3"
set "APP_DST=C:\Program Files\Bep Anh Trung"

if not exist "%VST3_DST%" mkdir "%VST3_DST%"
if not exist "%APP_DST%" mkdir "%APP_DST%"

set "INSTALLED=0"

for %%P in ("Bep Anh Trung.vst3" "Bep Anh Trung 2.vst3") do (
    if exist "%SRC%%%~P" (
        echo -^> Dang cai VST3: %%~P
        if exist "%VST3_DST%\%%~P" rmdir /s /q "%VST3_DST%\%%~P"
        xcopy /e /i /y /q "%SRC%%%~P" "%VST3_DST%\%%~P\" >nul
        set /a INSTALLED+=1
    )
)

for %%E in ("Bep Anh Trung.exe" "Bep Anh Trung 2.exe") do (
    if exist "%SRC%%%~E" (
        echo -^> Dang cai Standalone: %%~E
        copy /y "%SRC%%%~E" "%APP_DST%\%%~E" >nul
        set /a INSTALLED+=1
    )
)

if exist "%SRC%daw-scripts" (
    echo -^> Dang cai bo Script DAW ^(REAPER / FL Studio / Ableton^)...
    xcopy /e /i /y /q "%SRC%daw-scripts" "%APP_DST%\daw-scripts\" >nul
    set "FL_HW=%USERPROFILE%\Documents\Image-Line\FL Studio\Settings\Hardware"
    if exist "%SRC%daw-scripts\FL_BepAnhTrung_AutoColor" (
        if exist "%USERPROFILE%\Documents\Image-Line\FL Studio\Settings" (
            if not exist "!FL_HW!" mkdir "!FL_HW!"
            xcopy /e /i /y /q "%SRC%daw-scripts\FL_BepAnhTrung_AutoColor" "!FL_HW!\FL_BepAnhTrung_AutoColor\" >nul
            echo -^> Da cai script FL Studio Auto-Color vao: !FL_HW!\FL_BepAnhTrung_AutoColor
        )
    )
)

echo.
if %INSTALLED%==0 (
    echo [!] Khong tim thay file .vst3 hoac .exe cung thu muc voi file .bat nay.
    echo     Hay giai nen toan bo file .zip roi chay lai CAI-DAT-VST3.bat.
) else (
    echo ==============================================================
    echo   HOAN TAT! Da cai %INSTALLED% goi thanh cong:
    echo    - VST3       : %VST3_DST%
    echo    - Standalone : %APP_DST%
    echo   Hay mo DAW ^(FL Studio, Ableton, Cubase, REAPER...^) va quet lai plug-in.
    echo ==============================================================
)
echo.
pause
