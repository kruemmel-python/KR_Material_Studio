
@echo off
setlocal

set "BLENDER=H:\Blender\blender.exe"

if not exist "%BLENDER%" (
    echo ERROR: Blender not found.
    exit /b 1
)

if "%~1"=="" (
    echo Usage: EXTRACT_TEXTURES.cmd input.fbx
    exit /b 1
)

set "INPUT=%~f1"
set "OUTPUT=%~dpn1_Textures"

if not "%~2"=="" set "OUTPUT=%~f2"

"%BLENDER%" ^
    --background ^
    --factory-startup ^
    --python-exit-code 1 ^
    --python "%~dp0extract_fbx_textures.py" ^
    -- "%INPUT%" "%OUTPUT%"

exit /b %ERRORLEVEL%
