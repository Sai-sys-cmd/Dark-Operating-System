#!/bin/sh
# Compiles Bochs to WebAssembly. Runs inside web/Dockerfile, in Bochs' source.
#
#   build.sh objects   compile Bochs itself, which takes a few minutes
#   build.sh link      add our gui.cc and put it all together
set -eu

# Bochs uses setjmp for CPU exceptions. This makes that fast.
JUMPS="-fwasm-exceptions -sSUPPORT_LONGJMP=wasm"

case "$1" in
objects)
    # Bochs starts the PC and stays in its loop until you close it. A web page
    # can't do that, so stop once the PC is set up. darkos_run() takes over.
    sed -i 's|^      if (BX_SMP_PROCESSORS == 1) {|      emscripten_exit_with_live_runtime();\n&|' main.cc
    sed -i '1i #include <emscripten.h>' main.cc
    grep -q '^      emscripten_exit_with_live_runtime' main.cc

    CFLAGS="-O3 $JUMPS" CXXFLAGS="-O3 $JUMPS" emconfigure ./configure \
        --host=wasm32-unknown-linux --with-nogui --without-x \
        --enable-x86-64 --enable-cpu-level=6 --enable-repeat-speedups \
        --disable-docbook --disable-show-ips --disable-logging \
        --disable-large-ramfile --disable-assert-checks > configure.log
    emmake make -j"$(nproc)" > make.log 2>&1 || (tail -40 make.log; exit 1)
    ;;
link)
    cp /web/gui.cc gui/nogui.cc
    rm -f bochs gui/nogui.o gui/libgui.a
    emmake make LDFLAGS="-O3 $JUMPS -sMODULARIZE -sEXPORT_NAME=createBochs \
        -sENVIRONMENT=worker,node -sINVOKE_RUN=0 -sFORCE_FILESYSTEM \
        -sINITIAL_MEMORY=128MB -sSTACK_SIZE=1MB \
        -sEXPORTED_RUNTIME_METHODS=FS,callMain,HEAPU8" > link.log 2>&1 || (tail -40 link.log; exit 1)
    mkdir -p /out
    cp bochs /out/bochs.js
    cp bochs.wasm /out/bochs.wasm
    cp bios/BIOS-bochs-latest /out/bios.bin
    cp bios/VGABIOS-lgpl/VGABIOS-lgpl-latest.bin /out/vgabios.bin
    cp COPYING /out/bochs-license.txt
    ;;
esac
