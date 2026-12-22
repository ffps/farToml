@echo off
setlocal
set "VS=C:\Program Files (x86)\Microsoft Visual Studio\2017\BuildTools"
set "MSVC=%VS%\VC\Tools\MSVC\14.16.27023"
set "SDK=C:\Program Files (x86)\Windows Kits\10"
set "SDKVER=10.0.17763.0"
if not exist "%VS%\VC\Auxiliary\Build\vcvarsall.bat" (echo ERROR: VS2017 Build Tools not found& exit /b 1)
if not exist "%MSVC%\bin\Hostx64\x64\cl.exe" (echo ERROR: MSVC 14.16.27023 not found& exit /b 1)
if not exist "%SDK%\Include\%SDKVER%\um\Windows.h" (echo ERROR: Windows SDK %SDKVER% not found& exit /b 1)
if not exist "%~dp0..\toml11\single_include\toml.hpp" (echo ERROR: toml11 single_include\toml.hpp not found& exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvarsall.bat" x64 %SDKVER% -vcvars_ver=14.16.27023
if errorlevel 1 exit /b 1
pushd "%~dp0.."
cl /nologo /EHsc /std:c++17 /MD /utf-8 /W4 /I src tests\tomldoc-test.cpp /Fe:tests\tomldoc-test.exe
if errorlevel 1 goto :failed
tests\tomldoc-test.exe
if errorlevel 1 goto :failed
cl /nologo /EHsc /std:c++17 /MD /utf-8 /W4 /I src /I toml11\single_include tests\toml11tree-test.cpp /Fe:tests\toml11tree-test.exe
if errorlevel 1 goto :failed
tests\toml11tree-test.exe
if errorlevel 1 goto :failed
cl /nologo /EHsc /std:c++17 /MD /utf-8 /W4 /I src /I toml11\single_include tests\tomldocument-test.cpp /Fe:tests\tomldocument-test.exe
if errorlevel 1 goto :failed
tests\tomldocument-test.exe
if errorlevel 1 goto :failed
popd
exit /b 0
:failed
set "RESULT=%ERRORLEVEL%"
popd
exit /b %RESULT%
