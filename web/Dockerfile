# Builds the PC emulator for the browser version. It's a separate image because
# it takes a while, and only changes when the files in web/bochs/ do.
FROM emscripten/emsdk:5.0.0

# Bochs 3.1. Fetching by commit also checks that the code is what we expect.
ARG BOCHS_COMMIT=30cfd566ecc8deb33e56e801e32b444a7041b6d2
RUN git init -q /bochs && cd /bochs \
 && git fetch -q --depth 1 https://github.com/bochs-emu/Bochs.git "$BOCHS_COMMIT" \
 && git checkout -q FETCH_HEAD

WORKDIR /bochs/bochs
COPY bochs/build.sh /web/
RUN sh /web/build.sh objects
COPY bochs/gui.cc /web/
RUN sh /web/build.sh link
