@echo off
setlocal EnableExtensions

set "ROOT=%~dp0"
set "ROOT=%ROOT:~0,-1%"
set "VS=C:\Program Files (x86)\Microsoft Visual Studio\2017\BuildTools"
set "SDK=C:\Program Files (x86)\Windows Kits\10"
set "SDKVER=10.0.17763.0"

if not exist "%VS%\VC\Auxiliary\Build\vcvarsall.bat" (echo ERROR: VS2017 Build Tools not found& exit /b 1)
if not exist "%ROOT%\third_party\far-sdk\plugin.hpp" (echo ERROR: FAR SDK plugin.hpp not found& exit /b 1)
if not exist "%ROOT%\toml11\single_include\toml.hpp" (echo ERROR: toml11 4.4.0 not found at toml11\single_include\toml.hpp& exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvarsall.bat" x64 %SDKVER% -vcvars_ver=14.16.27023
if errorlevel 1 exit /b 1

if not exist "%ROOT%\bin" mkdir "%ROOT%\bin"
if exist "%ROOT%\bin\far-toml.dll" del /q "%ROOT%\bin\far-toml.dll"
if exist "%ROOT%\bin\far-toml-size.dll" del /q "%ROOT%\bin\far-toml-size.dll"

echo.
echo === Building FarToml.dll (/O1 /GL) ===
cl /nologo /EHsc /std:c++17 /MD /O1 /Gy /Gw /GL /W3 /utf-8 /DUNICODE /D_UNICODE /I"%ROOT%\third_party\far-sdk" /I"%ROOT%\toml11\single_include" /I"%ROOT%\src" /c "%ROOT%\src\plugin.cpp" /Fo"%ROOT%\bin\FarToml.obj"
if errorlevel 1 exit /b 1
rc /nologo /I"%ROOT%\src" /Fo"%ROOT%\bin\FarToml.res" "%ROOT%\src\far-toml.rc"
if errorlevel 1 exit /b 1
link /nologo /DLL /LTCG /OPT:REF /OPT:ICF /OUT:"%ROOT%\bin\FarToml.dll" /DEF:"%ROOT%\src\far-toml.def" "%ROOT%\bin\FarToml.obj" "%ROOT%\bin\FarToml.res" kernel32.lib user32.lib
if errorlevel 1 exit /b 1

echo.
for %%F in ("%ROOT%\bin\FarToml.dll") do echo FarToml.dll  %%~zF bytes

if exist "%ROOT%\help\FarTomlRus.hlf" copy /y "%ROOT%\help\FarTomlRus.hlf" "%ROOT%\bin\" >nul
if exist "%ROOT%\help\FarTomlEng.hlf" copy /y "%ROOT%\help\FarTomlEng.hlf" "%ROOT%\bin\" >nul

echo.
echo SUCCESS: "%ROOT%\bin\FarToml.dll"
