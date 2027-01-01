# DarkOS
#
#   On your computer (needs Docker, plus QEMU for `run`):
#     make iso      build dist/x86_64/kernel.iso inside Docker
#     make run      build it, then boot it in QEMU
#     make test     build it, then boot it headless and run the test suite
#     make web      build the version that runs in a browser, in dist/web
#     make test-web build that, then test it
#     make serve    build that, then open it at http://localhost:8000
#
#   Inside the build environment, or with a cross compiler installed:
#     make build-x86_64

ISO    := dist/x86_64/kernel.iso
KERNEL := dist/x86_64/kernel.bin
DISK   := dist/disk.img

# Use a bare-metal compiler if there is one, else the one from buildenv/.
CROSS ?= $(if $(shell command -v x86_64-elf-gcc),x86_64-elf-,x86_64-linux-gnu-)
CC := $(CROSS)gcc
LD := $(CROSS)ld

CFLAGS := -std=gnu11 -O2 -Wall -Wextra -Werror -I src/intf \
	-ffreestanding -fno-pic -fno-pie -fno-stack-protector \
	-fno-asynchronous-unwind-tables
# Interrupts land on whatever stack is in use, so nothing may live below rsp.
CFLAGS += -mno-red-zone
# Tasks don't save FPU/SSE registers, so the compiler must never use them.
CFLAGS += -mgeneral-regs-only
# Keep frame pointers: the panic screen walks them to print a backtrace.
CFLAGS += -fno-omit-frame-pointer -fno-optimize-sibling-calls

c_sources   := $(shell find src/impl -name '*.c')
asm_sources := $(shell find src/impl -name '*.asm')
objects     := $(c_sources:src/impl/%.c=build/%.c.o) $(asm_sources:src/impl/%.asm=build/%.asm.o)

.PHONY: build-x86_64
build-x86_64: $(ISO)

build/%.c.o: src/impl/%.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

build/%.asm.o: src/impl/%.asm Makefile
	@mkdir -p $(dir $@)
	nasm -f elf64 $< -o $@

$(KERNEL): $(objects) targets/x86_64/linker.ld
	@mkdir -p $(dir $@)
	$(LD) -n -z noexecstack --build-id=none -T targets/x86_64/linker.ld -o $@ $(objects)

# ---- Programs ---------------------------------------------------------------
# Each file in src/programs/ becomes a program in /bin. GRUB loads them along
# with the kernel.

programs        := $(patsubst src/programs/%.c,build/programs/bin/%,$(wildcard src/programs/*.c))
program_library := build/programs/lib/lib.o build/programs/shared/string.o build/programs/shared/fs_error.o

# They are loaded too far up for ordinary addresses, so make those relative.
PROGRAM_CFLAGS := $(filter-out -fno-pic -fno-pie,$(CFLAGS)) -fpie -I src/programs/lib

build/programs/%.o: src/programs/%.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(PROGRAM_CFLAGS) -MMD -MP -c $< -o $@

build/programs/shared/%.o: src/impl/kernel/%.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(PROGRAM_CFLAGS) -MMD -MP -c $< -o $@

.SECONDARY: $(programs:build/programs/bin/%=build/programs/%.o)
build/programs/bin/%: build/programs/%.o $(program_library) targets/x86_64/program.ld
	@mkdir -p $(dir $@)
	$(LD) -s -z noexecstack -z max-page-size=4096 --build-id=none -T targets/x86_64/program.ld -o $@ $< $(program_library)

-include $(wildcard build/programs/*.d build/programs/*/*.d)

# ---- The disc image ----------------------------------------------------------

$(ISO): $(KERNEL) $(programs) targets/x86_64/iso/boot/grub/grub.cfg
	rm -rf build/iso && mkdir -p build/iso && cp -r targets/x86_64/iso/boot build/iso/
	cp $(KERNEL) build/iso/boot/kernel.bin
	mkdir build/iso/boot/programs && cp $(programs) build/iso/boot/programs/
	grub-mkrescue -d /usr/lib/grub/i386-pc -o $@ --install-modules="normal multiboot2 regexp" \
		--locales= --fonts= --themes= build/iso 2> build/grub.log || (cat build/grub.log; exit 1)

-include $(c_sources:src/impl/%.c=build/%.c.d)

# ---- Commands for your computer ---------------------------------------------

comma := ,
DOCKER_IMAGE := darkos-buildenv
# As the current user, or on Linux everything it creates would belong to root
DOCKER_USER  := --user $(shell id -u):$(shell id -g)
DOCKER_RUN   := docker run --rm $(DOCKER_USER) -v "$(CURDIR)":/darkos $(DOCKER_IMAGE)

.PHONY: buildenv iso run test web test-web serve clean
buildenv:
	docker build -q -t $(DOCKER_IMAGE) buildenv

iso: buildenv
	$(DOCKER_RUN) make build-x86_64

# An empty 8 MiB disk. The signature marks it as one DarkOS may write to.
$(DISK):
	@mkdir -p $(dir $@)
	dd if=/dev/zero of=$@ bs=1048576 count=8 2> /dev/null
	printf 'DARKFS01' | dd of=$@ conv=notrunc 2> /dev/null

# Options for `make run`:
#   BIG=1    fill the whole screen
#   SOUND=   coreaudio (macOS), pa (Linux) or dsound (Windows)
#
# On a Mac the window starts out tiny, but you can drag its corner.
run: iso $(DISK)
	qemu-system-x86_64 -m 128 -boot d -cdrom $(ISO) \
		-drive file=$(DISK),format=raw,if=ide,index=0 -serial stdio \
		$(if $(filter Darwin,$(shell uname)),-display cocoa$(comma)zoom-to-fit=on) \
		$(if $(BIG),-full-screen) \
		$(if $(SOUND),-audiodev $(SOUND)$(comma)id=sound -machine pcspk-audiodev=sound)

test: iso
	$(DOCKER_RUN) python3 tests/run.py

# A PC emulator compiled to WebAssembly, with DarkOS in its CD drive. The first
# time takes a few minutes.
web: iso
	docker build -q -t darkos-web web
	rm -rf dist/web && mkdir -p dist/web
	docker run --rm $(DOCKER_USER) -v "$(CURDIR)/dist/web":/site darkos-web sh -c 'cp /out/* /site/'
	cp web/index.html web/style.css web/main.js web/worker.js web/licenses.txt web/preview.png $(ISO) dist/web/

test-web: web
	docker run --rm $(DOCKER_USER) -v "$(CURDIR)":/darkos:ro darkos-web node /darkos/web/test.js /darkos/dist/web

serve: web
	python3 -m http.server --directory dist/web 8000

clean:
	rm -rf build dist/x86_64 dist/web
