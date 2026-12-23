@echo off
rem Builds Loom Studio with Visual Studio 2022 (Desktop development with C++), CMake 3.22+ and Git.
rem JUCE and the ASIO SDK are downloaded automatically on the first run.
setlocal
cd /d "%~dp0"
where cmake >nul 2>nul || (echo CMake was not found. Install it from https://cmake.org/download/ & exit /b 1)
where git >nul 2>nul || (echo Git was not found. Install it from https://git-scm.com/ & exit /b 1)
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 || exit /b 1
cmake --build build --config Release --parallel || exit /b 1
"build\LoomTests_artefacts\Release\LoomTests.exe" || (echo Some tests failed. & exit /b 1)
set "OUT=dist\Loom Studio"
robocopy content "%OUT%\content" /E >nul
robocopy demo "%OUT%\demo" /E >nul
copy /y "build\LoomStudio_artefacts\Release\Loom Studio.exe" "%OUT%\" >nul || exit /b 1
copy /y packaging\README.txt "%OUT%\" >nul
copy /y LICENSE "%OUT%\LICENSE.txt" >nul
copy /y THIRD-PARTY.txt "%OUT%\" >nul
echo.
echo Ready: %OUT%\Loom Studio.exe
