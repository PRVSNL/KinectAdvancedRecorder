#!/bin/bash
# Builds Linux test binary (./build.sh linux) or the Windows exe (./build.sh, needs mingw-w64 + libz-mingw-w64-dev)
set -e; cd "$(dirname "$0")"; T=../third_party; I=$T/imgui; GF=$T/glfw
if [ "$1" = linux ]; then CXX=g++ CC=gcc; O=build-linux; else CXX=${CXX:-x86_64-w64-mingw32-g++-posix} CC=${CC:-x86_64-w64-mingw32-gcc-posix}; O=${OUT:-build-win}; fi
mkdir -p $O; F="-O2 -Isrc -I$I -I$I/backends -I$GF/include -I$T $EXTRA"; P=()
for f in src/*.cpp $I/imgui.cpp $I/imgui_draw.cpp $I/imgui_tables.cpp $I/imgui_widgets.cpp $I/backends/imgui_impl_glfw.cpp $I/backends/imgui_impl_opengl3.cpp; do o=$O/$(basename $f .cpp).o; [ $o -nt $f ] && [ -z "$(find src -name '*.h' -newer $o)" ] || $CXX -std=c++17 $F -Wall -Wno-misleading-indentation -Wno-parentheses -Wno-unknown-pragmas -c $f -o $o; P+=($o); done
if [ "$1" = linux ]; then $CXX ${P[@]} -o $O/KinectAdvancedRecorder ${GLFW_LIB:--lglfw} -lGL -lX11 -ldl -lz -lpthread
else for f in $GF/src/{context,init,input,monitor,platform,vulkan,window,egl_context,osmesa_context,null_init,null_monitor,null_window,null_joystick,win32_init,win32_joystick,win32_module,win32_monitor,win32_thread,win32_time,win32_window,wgl_context}.c; do o=$O/glfw_$(basename $f .c).o; [ -f $o ] || $CC -O2 -D_GLFW_WIN32 -DUNICODE -D_UNICODE $EXTRA -c $f -o $o; P+=($o); done
[ -z "$WINDRES" ] && WINDRES=x86_64-w64-mingw32-windres; [ "$WINDRES" = none ] || { $WINDRES res/app.rc -O coff -o $O/res.o; P+=($O/res.o); }
$CXX -static -s -mwindows ${P[@]} -o $O/KinectAdvancedRecorder.exe ${ZLIB:--lz} -lopengl32 -lgdi32 -lcomdlg32 -lole32 -lshell32 -luuid; fi; ls -la $O/KinectAdvancedRecorder*
