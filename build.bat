@echo off
setlocal

if not exist build mkdir build

gcc -I src -std=c11 -Wall -Wextra -Wpedantic src\*.c -o build\fs.exe
if errorlevel 1 exit /b 1

echo Build OK: build\fs.exe
