@echo off
rem Run in a x64 Native Tools Command Prompt for VS 2022.
cd /d "%~dp0"
if not exist build mkdir build
cl /nologo /std:c++20 /O2 /MT /EHsc /utf-8 /W4 /DUNICODE /D_UNICODE /Fobuild\ /Febuild\AICompanionFramework.exe programa\main.cpp comctl32.lib /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED "/MANIFESTDEPENDENCY:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='amd64' publicKeyToken='6595b64144ccf1df' language='*'" || exit /b 1
echo BUILD OK
