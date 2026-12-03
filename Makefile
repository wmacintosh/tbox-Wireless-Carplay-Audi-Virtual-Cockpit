CC ?= clang
CFLAGS ?= -Wall -Wextra -Werror -O2 -Iinclude -pthread

.PHONY: test test-net test-observe inspect clean

test-observe: build/test_observe
	./build/test_observe

build/test_observe: tests/test_observe.cpp zygisk_probe/jni/observe.h include/tbox_ipc.h
	mkdir -p build
	c++ -std=c++17 -Wall -Wextra -Werror -O2 -Iinclude -pthread tests/test_observe.cpp -o $@

test-net: build/test_net
	./build/test_net

build/test_net: tests/test_net.c include/tbox_net.h
	mkdir -p build
	$(CC) $(CFLAGS) tests/test_net.c -o $@

test: build/test_ipc_and_shims
	./build/test_ipc_and_shims

build/test_ipc_and_shims: tests/test_ipc_and_shims.c src/tbox_forward_shim.c src/tbox_reverse_shim.c include/tbox_ipc.h
	mkdir -p build
	$(CC) $(CFLAGS) -DTBOX_HOST_TEST tests/test_ipc_and_shims.c src/tbox_forward_shim.c src/tbox_reverse_shim.c -o $@

inspect:
	python3 scripts/inspect_tbox_symbols.py

clean:
	rm -rf build

