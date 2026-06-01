buildres:
	i686-w64-mingw32-windres resources.rc resources.o

build:
	i686-w64-mingw32-g++ -std=c++20 -O2 -Wall -D_WIN32_WINNT=0x0501 -municode main.cpp resources.o -o lunastore.exe -static -static-libgcc -static-libstdc++ -Wl,--subsystem,windows:5.01 -lurlmon -lshlwapi -lshell32 -lcomctl32 -lgdi32

l-test: build
	wine lunacompanion.exe

test: build
	lunacompanion.exe

fullbuild: buildres build