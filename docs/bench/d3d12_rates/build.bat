@echo off
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do call "%%i\VC\Auxiliary\Build\vcvars64.bat" > nul
cl /nologo /std:c++17 /EHsc /O2 /DNOMINMAX main.cpp /Fe:d3d12_rates.exe d3d12.lib dxgi.lib dxguid.lib
