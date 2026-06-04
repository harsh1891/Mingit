@echo off
setlocal

g++ -std=c++1z -Iinclude src/main.cpp src/MiniGit.cpp -o minigit.exe
if errorlevel 1 (
    echo Build failed.
    exit /b 1
)

echo Built minigit.exe
