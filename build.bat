@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsall.bat" x64
cd "d:\work\1\1\1\1\qt_ocr_deepseek\Desktop_Qt_5_15_2_MSVC2019_64bit-Release1111111111"
nmake -f Makefile.Release
pause