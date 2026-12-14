@echo off
setlocal
where cl >nul 2>&1
if errorlevel 1 (
    if not exist "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" (
        echo Open a Visual Studio x64 Native Tools prompt and run this script.
        exit /b 1
    )
    call "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
    if errorlevel 1 exit /b 1
)
set "build=%TEMP%\cdtp-sim-%RANDOM%-%RANDOM%"
mkdir "%build%" || exit /b 1
pushd "%build%" || exit /b 1
cl /nologo /EHsc /O2 /MT /W4 /WX /std:c++17 /DUNICODE /D_UNICODE /I"%~dp0..\src" "%~dp0simulator.cpp" "%~dp0..\src\gesture.cpp" /Fe:"%~dp0CDTP-Simulator.exe" /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib
set "result=%errorlevel%"
popd
exit /b %result%
