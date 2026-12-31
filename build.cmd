@echo off
setlocal
cd /d "%~dp0"
if not defined KR_HOME set "KR_HOME=H:\KR-Compiler\KR-Compiler-Windows-x64-v4.3.1"
set "PATH=%KR_HOME%\toolchain\bin;%PATH%"
if not exist KR_BUILD mkdir KR_BUILD

echo [1/4] Rust Core DLL...
rustc --edition 2021 -O --crate-type cdylib -D warnings src\rust\kr_mat_core.rs -o KR_BUILD\kr_mat_core.dll || exit /b 1

echo [2/4] Go CLI ^& MCP Server...
pushd src\go
go build -o "%~dp0KR_BUILD\kr-material.exe" . || (popd & exit /b 1)
popd

echo [3/4] C++20 / OpenGL GLSL PBR GUI...
g++.exe -std=c++20 -O2 -Wall -Wextra -Werror -static -mwindows src\cpp\kr_material_studio.cpp -lopengl32 -lgdi32 -luser32 -lole32 -luuid -lshell32 -lcomdlg32 -lcomctl32 -lpsapi -o KR_BUILD\KR_Material_Studio.exe || exit /b 1

echo [4/4] KR Compiler IDE ABI Harness...
pushd "%KR_HOME%"
runtime\jdk\bin\java.exe -cp bin DesktopBuildHarness "%~dp0engine_kr" WINDOWS > "%~dp0KR_BUILD\kr_ide_build.log" 2>&1 || (type "%~dp0KR_BUILD\kr_ide_build.log" & popd & exit /b 1)
popd
echo BUILD OK: KR_BUILD\KR_Material_Studio.exe, KR_BUILD\kr-material.exe, KR_BUILD\kr_mat_core.dll
