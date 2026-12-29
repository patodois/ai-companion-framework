# Building

You need Windows and Visual Studio 2022 Build Tools with C++. No library has to be downloaded.

In a *x64 Native Tools Command Prompt for VS 2022*:

    build.bat     build\AICompanionFramework.exe
    test.bat      the tests that need neither a game nor a model

`build.bat account` makes `build\account\AICompanionFramework.exe`, which can also use the player's account on a service that builds the request itself (`program/account.h`). It is off in the ordinary build and is not part of the link yet.

What to ship with a game or a mod: `AICompanionFramework.exe`, `package\AICompanionFramework.ini`, `LICENSE` and `docs\PROTOCOL.md`, in one folder.
