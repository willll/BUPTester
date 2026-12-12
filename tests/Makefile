all: host_test logic_test

host_test: host_test.c ../src/memtest.c ../src/memtest.h
	cc -Wall -Wextra -O1 -o $@ host_test.c
	./host_test

logic_test: logic_test.cxx ../src/saves.cxx ../src/bad_blocks.cxx ../src/raw_backup.cxx ../src/*.hpp ../src/memtest.h
	c++ -std=c++17 -Wall -Wextra -O1 -o $@ logic_test.cxx ../src/saves.cxx ../src/bad_blocks.cxx ../src/raw_backup.cxx
	./logic_test

.PHONY: all host_test logic_test
