CC ?= clang
CFLAGS ?= -Wall -Wextra -Werror -O2 -Iinclude -pthread

.PHONY: test inspect clean

test: build/test_ipc_and_shims
	./build/test_ipc_and_shims

build/test_ipc_and_shims: tests/test_ipc_and_shims.c src/tbox_forward_shim.c src/tbox_reverse_shim.c include/tbox_ipc.h
	mkdir -p build
	$(CC) $(CFLAGS) -DTBOX_HOST_TEST tests/test_ipc_and_shims.c src/tbox_forward_shim.c src/tbox_reverse_shim.c -o $@

inspect:
	python3 scripts/inspect_tbox_symbols.py

clean:
	rm -rf build
