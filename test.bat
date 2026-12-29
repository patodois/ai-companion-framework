@echo off
rem Run in a x64 Native Tools Command Prompt for VS 2022.
cd /d "%~dp0"
if not exist build mkdir build
cl /nologo /std:c++20 /EHsc /utf-8 /W4 /Fobuild\ /Febuild\tests.exe program\tests.cpp || exit /b 1
build\tests.exe || exit /b 1
echo TESTS OK
