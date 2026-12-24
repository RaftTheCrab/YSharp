@echo off
setlocal

set "VCVARS=C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" (
    echo vcvars64.bat not found at %VCVARS%
    exit /b 1
)

call "%VCVARS%" >nul || exit /b 1

if not exist "build" mkdir "build"

cl /nologo /std:c++20 /EHsc /W4 /I compiler\bootstrap\libysc ^
    compiler\bootstrap\cli\main.cpp ^
    compiler\bootstrap\libysc\diag.cpp ^
    compiler\bootstrap\libysc\lexer.cpp ^
    compiler\bootstrap\libysc\parser.cpp ^
    compiler\bootstrap\libysc\c_interop.cpp ^
    compiler\bootstrap\libysc\generics.cpp ^
    compiler\bootstrap\libysc\sema.cpp ^
    compiler\bootstrap\libysc\codegen_types.cpp ^
    compiler\bootstrap\libysc\codegen_iface.cpp ^
    compiler\bootstrap\libysc\codegen_c.cpp ^
    /Fo:build\ /Fe:build\ysc.exe || exit /b 1

echo Built build\ysc.exe
