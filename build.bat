@echo off
rem Builds FeffeTrain.asi. Needs Git and Python 3 in PATH.
if not exist vicehook git clone https://github.com/0x000NULL/vicehook.git
git -C vicehook checkout d36138a8c31ee5f8bd31d08be7590c94ad9d4d18 || goto :error
python -m pip install ziglang || goto :error
python -m ziglang dlltool -m i386:x86-64 -d vh.def -l libViceHook.a || goto :error
python -m ziglang c++ -target x86_64-windows-gnu -shared -Os -s -std=c++17 -DNOMINMAX -Ivicehook/sdk/inc src/FeffeTrain.cpp libViceHook.a -luser32 -o FeffeTrain.asi || goto :error
echo Done: FeffeTrain.asi
exit /b 0
:error
echo Build failed.
exit /b 1
