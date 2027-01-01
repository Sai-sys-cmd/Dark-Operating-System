FROM debian:trixie-slim

# grub-pc-bin (GRUB's BIOS boot modules) only exists for amd64, so it is
# downloaded for that architecture and unpacked by hand. It holds data files
# only, so this works the same on Intel PCs and on Apple Silicon.
RUN dpkg --add-architecture amd64 \
 && apt-get update \
 && apt-get install -y --no-install-recommends \
        make nasm gcc-x86-64-linux-gnu binutils-x86-64-linux-gnu binutils \
        grub-common xorriso mtools qemu-system-x86 python3 \
 && cd /tmp && apt-get download grub-pc-bin:amd64 \
 && dpkg -x grub-pc-bin_*.deb /tmp/grub && mkdir -p /usr/lib/grub \
 && cp -r /tmp/grub/usr/lib/grub/i386-pc /usr/lib/grub/ \
 && rm -rf /tmp/grub /tmp/*.deb /var/lib/apt/lists/*

WORKDIR /darkos
