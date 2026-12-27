@echo off
setlocal
cd /d "%~dp0"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do set VS=%%i
call "%VS%\VC\Auxiliary\Build\vcvarsall.bat" x64_x86 >nul || exit /b 1
if not exist bin mkdir bin
if not exist build\gen mkdir build\gen
python src\gen.py "%WindowsSdkDir%Include\%WindowsSDKVersion%um\gl\gl.h" src\GL\glext.h "%SystemRoot%\SysWOW64\opengl32.dll" build\gen\wrappers.inc || exit /b 1
cl /nologo /O2 /MT /EHsc /W3 /Isrc /Ibuild\gen /Fobuild\ /LD src\anthracite.cpp /Fe:bin\opengl32.dll /link /IMPLIB:build\anthracite.lib /SAFESEH:NO /MAP:build\anthracite.map || exit /b 1
