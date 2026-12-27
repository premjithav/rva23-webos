CC      ?= gcc
CFLAGS  := -O3 -Wall -Wextra -Werror -std=c11
CORE_SRCS := mmu.c rvc.c csr.c fpu.c devices.c cpu.c machine.c
CLI_SRCS  := $(CORE_SRCS) main_cli.c
WASM_SRCS := $(CORE_SRCS) main_wasm.c

.PHONY: all native asan wasm clean

all: native

build:
	mkdir -p build

native: build
	$(CC) $(CFLAGS) $(CLI_SRCS) -lm -o build/rva23-vm

asan: build
	$(CC) -O1 -g -fsanitize=address,undefined -Wall -Wextra -Werror -std=c11 $(CLI_SRCS) -lm -o build/rva23-vm-asan

wasm: build
	docker run --rm -v "$$(pwd):/src" -w /src emscripten/emsdk:3.1.50 emcc \
	  -O3 -Wall -Wextra -Werror -std=c11 $(WASM_SRCS) \
	  -s MODULARIZE=1 -s EXPORT_ES6=1 \
	  -s FILESYSTEM=0 -s ALLOW_MEMORY_GROWTH=1 \
	  -s INITIAL_MEMORY=96MB \
	  -s EXPORTED_FUNCTIONS='["_vm_init","_vm_alloc","_vm_free","_vm_load_raw","_vm_load_elf","_vm_set_boot_regs","_vm_step","_vm_uart_rx","_vm_uart_tx","_vm_is_halted","_vm_instret","_vm_wfi_count","_vm_snapshot_size","_vm_snapshot_write","_vm_restore_snapshot","_vm_ram_ptr","_vm_input_event"]' \
	  -s EXPORTED_RUNTIME_METHODS='["wasmMemory"]' \
	  -o build/rva23-vm.js
	ls -lh build/rva23-vm.js build/rva23-vm.wasm

clean:
	rm -rf build
