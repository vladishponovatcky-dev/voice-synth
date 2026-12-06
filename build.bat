@echo off
chcp 65001 >nul
cd /d "%~dp0"
echo === Voice Synth: сборка VST3 ===
where cmake >nul 2>nul
if not errorlevel 1 goto build
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto novs
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto novs
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=x64 >nul
where cmake >nul 2>nul
if errorlevel 1 goto novs
:build
cmake -B build -A x64
if errorlevel 1 ( echo [!] Ошибка настройки. Пришли Claude текст выше. & pause & exit /b 1 )
cmake --build build --config Release --target VoiceSynth_VST3 VoiceSynthMic_VST3
if errorlevel 1 ( echo [!] Ошибка сборки. Пришли Claude текст выше. & pause & exit /b 1 )
echo.
echo Копирую в C:\Program Files\Common Files\VST3 ...
xcopy /E /I /Y "build\VoiceSynth_artefacts\Release\VST3\Voice Synth.vst3" "%CommonProgramFiles%\VST3\Voice Synth.vst3" >nul
xcopy /E /I /Y "build\VoiceSynthMic_artefacts\Release\VST3\Voice Synth Mic.vst3" "%CommonProgramFiles%\VST3\Voice Synth Mic.vst3" >nul
if errorlevel 1 ( echo [!] Нет прав. Запусти build.bat правой кнопкой - "Запуск от имени администратора". & pause & exit /b 1 )
echo Готово! Теперь в FL: Options - Manage plugins - Find installed plugins.
pause
exit /b 0
:novs
echo [!] Не найдены Visual Studio Build Tools с C++. Смотри README.txt, шаг 1.
pause
exit /b 1
