@echo off
rem 一键编译（调用 PowerShell 脚本），需要 MinGW-w64 g++ 在 PATH 中
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build.ps1" %*
