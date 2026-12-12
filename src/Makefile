WINDRES_FLAGS ?=

buildres:
	i686-w64-mingw32-windres $(WINDRES_FLAGS) resources.rc resources.o

build:
	i686-w64-mingw32-g++ -std=c++20 -O2 -Wall -D_WIN32_WINNT=0x0501 -municode -Ithird_party/openssl/include main.cpp net.cpp resources.o -o lunabox.exe -static -static-libgcc -static-libstdc++ -Wl,--subsystem,windows:5.01 -Wl,--start-group third_party/openssl/lib/libssl.a third_party/openssl/lib/libcrypto.a -Wl,--end-group -lws2_32 -lshlwapi -lshell32 -lcomctl32 -luxtheme -lgdi32 -lgdiplus -lole32 -loleaut32 -luuid -lwinmm -lversion -lpsapi -lmsimg32

l-test: fullbuild
	wine lunabox.exe

test: fullbuild
	lunabox.exe

unit-test:
	g++ -std=c++20 -O2 -Wall -Wextra -Werror ../tests/unit_tests.cpp -o ../tests/unit_tests && ../tests/unit_tests

fullbuild: buildres build