CXX      := g++
CC       := gcc
CXXFLAGS := -std=c++26 -O2 -DNDEBUG -Iinclude -I.
CFLAGS   := -O2
GTK      := $(shell pkg-config --cflags --libs gtk+-3.0 webkit2gtk-4.1)

code_dumper: src/main.cpp include/config.hpp include/dumper.hpp include/glob.hpp third_party/tinyfiledialogs.c third_party/tinyfiledialogs.h third_party/webview.h third_party/json.hpp
	$(CC)  $(CFLAGS) -c third_party/tinyfiledialogs.c -o tinyfiledialogs.o
	$(CXX) $(CXXFLAGS) src/main.cpp tinyfiledialogs.o $(GTK) -ljemalloc -s -o code_dumper

clean:
	rm -f code_dumper tinyfiledialogs.o

.PHONY: clean
