@echo off
rem 一键编译 planet64.exe
rem 关键参数：-finput-charset=UTF-8 -fexec-charset=GBK
rem 作用：源码是 UTF-8，Win32 界面按 GBK(ANSI) 显示中文，
rem       这两个参数让 g++ 把中文字符串转成 GBK，否则面板全是乱码。

set GPP=F:\minGW-64\mingw64\bin\g++.exe

"%GPP%" -O2 -std=c++17 -static -finput-charset=UTF-8 -fexec-charset=GBK ^
  -o planet64.exe desktop\main.cpp ^
  -lopengl32 -lgdi32 -luser32 -lcomctl32

if %errorlevel%==0 (
  echo [OK] 编译成功: planet64.exe
) else (
  echo [ERR] 编译失败
)
pause
