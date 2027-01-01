# Security

DarkOS is a learning project. Programs in `/bin` run in user mode with their own
memory, and the kernel checks what they ask for. But the built-in commands are
part of the kernel, there are no users or file permissions, and nobody has
reviewed it. Don't use it for anything that matters.

If you find a bug, including one that looks like a security problem, please
[open an issue](https://github.com/Sai-sys-cmd/Dark-Operating-System/issues).
