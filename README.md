# DarkOS

A 64-bit operating system kernel for x86 PCs, written in C and assembly. It boots from its own ISO into a shell with files, pipes and background tasks, and runs programs like a text editor, Snake and Pong.

**[Try it in your browser](https://sai-sys-cmd.github.io/Dark-Operating-System/)**. Nothing to install, and there are on-screen keys for phones.

![DarkOS running shell commands, then Snake and Pong](docs/demo.gif)

## What it does

- **Runs many things at once.** The timer interrupts whatever is running 100 times a second and switches to the next task, so a stuck program can't freeze the rest.
- **Keeps programs in their place.** Each program gets its own memory and can't touch the kernel, the hardware or other programs. Try `intruder`, which attempts exactly that.
- **Has a real shell.** [41 commands](COMMANDS.md) with pipes, `>` and `>>`, `&`, quotes, Tab completion, history and Ctrl+C.
- **Keeps your files.** Directories and files live in memory, and `sync` saves them to disk. Losing power in the middle of a save leaves the previous one intact.
- **Explains its crashes.** A bug in the kernel shows what went wrong and which functions led there. Try `crash null`.
- **Has things to do**: a text editor, Snake, and Pong with sound, against a friend or the computer.

| `top` with two busy tasks | `crash null` |
| --- | --- |
| ![The top command](docs/top.png) | ![The crash screen](docs/crash.png) |

## Run it on your computer

The easy way: download `darkos.iso` from the [latest release](https://github.com/Sai-sys-cmd/Dark-Operating-System/releases/latest) and start it with `qemu-system-x86_64 -cdrom darkos.iso`.

To build it yourself, you need [Docker](https://www.docker.com/) to build it and [QEMU](https://www.qemu.org/) to run it (`brew install qemu` on a Mac, `apt install qemu-system-x86` on Ubuntu or Debian).

```sh
make run
```

This builds the ISO, creates a small virtual disk for your files, and boots it. Your terminal is connected to DarkOS as well, so you can type there or in the QEMU window.

Type `shutdown` to save your files and quit. Ctrl+C only reaches DarkOS from the QEMU window: in the terminal it closes QEMU without saving.

Add `BIG=1` to fill the whole screen. For sound, add `SOUND=coreaudio` on a Mac, or `SOUND=pa` on Linux.

<details>
<summary>On Windows, or without <code>make</code></summary>

In PowerShell:

```sh
docker build -t darkos-buildenv buildenv
docker run --rm -v "${pwd}:/darkos" darkos-buildenv make build-x86_64
qemu-system-x86_64 -m 128 -cdrom dist/x86_64/kernel.iso
```

This starts it without a disk, so files are gone when you close it.

</details>

Things to type first:

```
help
cat welcome.txt | grep 2025
echo hello > note.txt
edit note.txt
spin &
top
intruder
snake
```

[COMMANDS.md](COMMANDS.md) lists every command.

## How it works

1. **GRUB** loads the kernel and starts it in 32-bit mode.
2. **`boot/main.asm`** checks the CPU, maps the first 4 GiB of memory and switches to 64-bit mode. Page 0 is left out on purpose, so using a null pointer crashes right away.
3. **`main.c`** starts everything else: interrupts, memory, timer, keyboard, files and disk.
4. **The shell** starts each command as its own task, and waits for it unless the line ends in `&`.
5. **Programs** are ELF files in `/bin`. The kernel gives each one an address space and runs it in the CPU's user mode. From there it can only compute, and ask the kernel for everything else with a system call.

| Where | What |
| --- | --- |
| [`src/impl/x86_64/boot/`](src/impl/x86_64/boot) | Getting from GRUB to C |
| [`src/impl/x86_64/`](src/impl/x86_64) | Hardware: interrupts, screen, keyboard, timer, clock, speaker, serial port, disk |
| [`src/impl/kernel/task.c`](src/impl/kernel/task.c) | Switching between tasks |
| [`src/impl/kernel/pages.c`](src/impl/kernel/pages.c), [`heap.c`](src/impl/kernel/heap.c) | Handing out memory |
| [`src/impl/kernel/fs.c`](src/impl/kernel/fs.c), [`store.c`](src/impl/kernel/store.c) | Files, and saving them to disk |
| [`src/impl/kernel/program.c`](src/impl/kernel/program.c), [`syscall.c`](src/impl/kernel/syscall.c) | Loading programs, and what they can ask for |
| [`src/impl/kernel/panic.c`](src/impl/kernel/panic.c), [`symbols.c`](src/impl/kernel/symbols.c) | The crash screen |
| [`src/impl/kernel/shell.c`](src/impl/kernel/shell.c), [`commands.c`](src/impl/kernel/commands.c) | The shell and its commands |
| [`src/programs/`](src/programs) | The programs, and the library they use |
| [`web/`](web) | The browser version |
| [`src/intf/`](src/intf) | Headers. Start here to see what each part offers |

### Write your own program

Save this as `src/programs/hello.c`, run `make run`, and type `hello Sai`:

```c
#include "darkos.h"

int main(int argc, char **argv) {
    print_fmt("Hello, %s!\n", argc > 1 ? argv[1] : "world");
    return 0;
}
```

[`darkos.h`](src/programs/lib/darkos.h) lists everything a program can use. To show it in `help` too, add a line to `program_commands` in `commands.c`.

### The browser version

The page runs the same ISO. [Bochs](https://github.com/bochs-emu/Bochs), a PC emulator, is compiled to WebAssembly, with [a small display driver](web/bochs/gui.cc) that hands the screen to JavaScript and takes key presses back. Files you `sync` are kept in your browser.

`make serve` builds it and serves it at http://localhost:8000.

## Tests

```sh
make test
```

This runs 25 tests that boot DarkOS in QEMU and use it: typing on the emulated keyboard, reading the screen from video memory, pulling the plug during a save, attacking the kernel, crashing it on purpose, and playing Snake and Pong. `make test-web` does the same for the browser version. GitHub Actions runs both on every pull request.

## Then and now

I started DarkOS in March 2025. The first version showed this when it booted:

![The 2025 boot screen, listing commands that didn't exist](docs/2025/running.png)

None of it was real. The memory and disk numbers were made up, and the commands were just text. The leftover `commands.nd, history` at the bottom is a scrolling bug.

In December 2026 I came back to make it true. 27 of those 32 commands now work, and the numbers are measured. The other five are `env`, `ln`, `chmod` and `chown`, which need features DarkOS doesn't have, and `ip`, which needs a network.

The original Pong ran as fast as the CPU could go, and only one player could move at a time. I rebuilt it all with help from Claude Code. More pictures from 2025 are in [`docs/2025`](docs/2025).

## What's missing

- **Networking.**
- **Users and permissions.** Programs can't touch each other's memory, but any of them can change any file.
- **Programs that start other programs**, or read what is piped into them. Only the built-in commands can do that.
- **UEFI.** It needs a BIOS, or a PC with legacy boot.
- **Testing on real hardware.** So far it has only run in QEMU and Bochs.

It never writes to a disk that isn't already a DarkOS disk, unless you run `mkfs --erase-disk`.

## Credits

The boot code, the original screen driver and the first build setup came from CodePulse's YouTube series [Write Your Own 64-bit Operating System Kernel From Scratch](https://github.com/davidcallanan/os-series), which is a great place to start if you want to make your own.

The browser version is possible thanks to [Bochs](https://github.com/bochs-emu/Bochs) (LGPL) and [Emscripten](https://emscripten.org/). [GRUB](https://www.gnu.org/software/grub/) (GPL) starts DarkOS from the ISO.

## License

[MIT](LICENSE)
