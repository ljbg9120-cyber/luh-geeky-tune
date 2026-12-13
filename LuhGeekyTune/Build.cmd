@echo off
setlocal
cd /d "%~dp0.."
where cl.exe >nul 2>&1 || (echo Run from x64 Native Tools Command Prompt for Visual Studio 2022. & exit /b 1)
where cmake.exe >nul 2>&1 || (echo CMake 3.22 or newer is required. & exit /b 1)
where ninja.exe >nul 2>&1 || (echo Install Ninja or the Visual Studio CMake tools. & exit /b 1)
set "BUILD=build-%RANDOM%-%RANDOM%"
if exist "%BUILD%" exit /b 1
python LuhGeekyTune\tools\build_bank.py || exit /b 1
cmake -S LuhGeekyTune -B "%BUILD%" -G Ninja -DCMAKE_BUILD_TYPE=Release || exit /b 1
cmake --build "%BUILD%" -j 4 || exit /b 1
ctest --test-dir "%BUILD%" --output-on-failure || exit /b 1
python LuhGeekyTune\installer\build.py "%BUILD%" "%BUILD%\dist" --sandbox-test || exit /b 1
echo Setup built in %CD%\%BUILD%\dist
endlocal

