@echo off
setlocal EnableExtensions
rem Converts the Elite Force Bink cutscenes to H.264 MP4 for the Vita (hardware playback).
rem Usage: convert_videos.bat ["path\to\BaseEF\pak0.pk3"] ["path\to\ffmpeg.exe"] ["output dir"]
rem Missing arguments are asked for. Default output: a "video" folder next to this file.

set "PAK=%~1"
set "FFMPEG=%~2"
set "OUT=%~3"
set "HERE=%~dp0"

where python >nul 2>nul
if errorlevel 1 (
  echo ERROR: Python 3 was not found in PATH. Install it from https://www.python.org/ and tick "Add python to PATH".
  goto :fail
)

if "%PAK%"=="" set /p "PAK=Path to pak0.pk3 (from the retail BaseEF folder): "
set "PAK=%PAK:"=%"
if not exist "%PAK%" (
  echo ERROR: pak0.pk3 not found: "%PAK%"
  goto :fail
)

if "%FFMPEG%"=="" (
  where ffmpeg >nul 2>nul
  if not errorlevel 1 (
    set "FFMPEG=ffmpeg"
  ) else (
    set /p "FFMPEG=Path to ffmpeg.exe (needs Bink decoder + libx264, e.g. gyan.dev full build): "
  )
)
set "FFMPEG=%FFMPEG:"=%"
if /i not "%FFMPEG%"=="ffmpeg" if not exist "%FFMPEG%" (
  echo ERROR: ffmpeg not found: "%FFMPEG%"
  goto :fail
)

"%FFMPEG%" -hide_banner -decoders 2>nul | findstr /i "bink" >nul
if errorlevel 1 (
  echo ERROR: this ffmpeg has no Bink decoder. Use a "full" build, e.g. from https://www.gyan.dev/ffmpeg/builds/
  goto :fail
)
"%FFMPEG%" -hide_banner -encoders 2>nul | findstr /i "libx264" >nul
if errorlevel 1 (
  echo ERROR: this ffmpeg has no libx264 encoder. Use a "full" build, e.g. from https://www.gyan.dev/ffmpeg/builds/
  goto :fail
)

if "%OUT%"=="" set "OUT=%HERE%video"
set "OUT=%OUT:"=%"

echo Converting videos from "%PAK%" to "%OUT%" (this can take several minutes)...
python "%HERE%convert_videos.py" "%PAK%" "%OUT%" "%FFMPEG%"
if errorlevel 1 (
  echo ERROR: the conversion failed, see the messages above.
  goto :fail
)

echo.
echo Done. Copy the .mp4 files from
echo   %OUT%
echo to the Vita folder
echo   ux0:data/voyagersp/baseEF/video/
echo These files are the game's copyrighted content: personal use only, do not share them.
endlocal
pause
exit /b 0

:fail
echo.
endlocal
pause
exit /b 1
