# Everything needed to build the ROM, the converter and the tests, on any
# system that runs Docker: BlocksDS, the Nitro Engine Advanced fork this port
# is written on, the dswifi fork its wireless is, ptexconv, a host compiler
# and CMake.
#
#   docker compose build                       # the default image
#   docker compose build --build-arg WITH_TEAK=1
#       ... with the DSi's DSP toolchain as well (the teak-llvm and libteak
#       forks). The first is copied from its own image, TEAK_LLVM_IMAGE; if
#       that cannot be had, docker/teak-llvm/Dockerfile makes it (it compiles
#       clang: allow an hour and several GB of memory). Without it the ROM
#       builds all the same, with no DSP audio -- which is an experiment, off
#       by default in the game.
#   docker compose build --build-arg WITH_QT=1
#       ... with Qt 6.8 as well, to build the converter's window
#       (hlds-convert-gui) in the container: a check that it builds. The
#       program is linked to the container's Qt; to use it, build it where
#       it is to run (see the README).
#
# What it is made of is pinned: the BlocksDS image just below, the rest in
# versions.env. Only those two files and fetch.sh go into the image, so it holds the tools and nothing of
# the game or of this repository.

ARG BLOCKSDS_IMAGE=skylyrac/blocksds:slim-v2.1.0@sha256:243a60f699c532b3b3d0a56a3931c1e7226bb3d34b283c0f789a684956c01832
# (Its tag is TEAK_LLVM_COMMIT of versions.env, which the copy is checked by.)
ARG TEAK_LLVM_IMAGE=ghcr.io/crowbards/half-life-nds-port-teak-llvm:1ef439c1f2f647255f9c604ddd61b95c4b96a879
ARG WITH_TEAK=0
ARG WITH_QT=0

# ---------------------------------------------------------------- the tools
FROM ${BLOCKSDS_IMAGE} AS base

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential g++ cmake ninja-build git ca-certificates \
        python3 python3-venv python3-pip && \
    rm -rf /var/lib/apt/lists/*

COPY versions.env fetch.sh blocksds-*.patch /opt/hlds/

# BlocksDS's libraries and start-up files, at the commit the game is pinned
# to (versions.env), built from source over the image's own release. So is its
# ndstool, which writes what the ARM7's start-up code of that commit needs into
# a ROM's header. The other tools are the release's: the pinned commit's (grit,
# mmutil...) are the same but for compiler flags and a warning. The version.txt
# written reads BLOCKSDS_VERSION, which every build checks
# (tools/blocksds_pin.py). Its libnds is taken at BLOCKSDS_LIBNDS_COMMIT when
# that is set: a fix there the SDK does not point at yet, or an earlier commit
# when the SDK's breaks us.
# Then its patches (blocksds-libnds-*.patch):
#   comq                 its message queue between threads: waiting threads no
#                        longer wake each other for ever, freeing it wakes
#                        them, timeouts are in microseconds, a size over 16
#                        bits or a null queue is refused
#   dlfcn-veneers        its loader sets aside veneer room for each B, the only
#                        branch that can need one, not for each relocation
#   dlmalloc-contiguous  the heap's free top is still extended after a malloc
#                        has failed once
#   dlmalloc-init-race   two threads making the first ITCM, DTCM or Slot-2
#                        allocation at once are not given the same memory
#   dsi-dldi             a program started in DSi mode from a flashcard finds its
#                        card: it was looked for in the console's SD slot
#   dsi-sd               a program with a DS header running in DSi mode is
#                        offered the SD card
#   sdmmc-read           a read of the DSi's SD card is over only once all of
#                        it is in memory: a program told too early read what
#                        was there before, and no error said so
#   sdmmc-wait           while the DSi's SD card answers, the ARM7's other
#                        threads run: it was halted, so the sound broke up
#                        when a card took longer than the sound is ahead
#   start                a DSi running a program in DS mode is not taken for
#                        one in DSi mode; the word the two processors meet by
#                        is cleared, or a program started over another without
#                        the power going off can wait for ever; and the end of
#                        the heap is worked out by the one instruction that
#                        Porchlight's loader looks for, to keep room for itself
ARG SDK_JOBS=4
RUN . /opt/hlds/versions.env && \
    sh /opt/hlds/fetch.sh "$BLOCKSDS_REPO" "$BLOCKSDS_COMMIT" /tmp/blocksds libs sys tools/ndstool && \
    if [ -n "$BLOCKSDS_LIBNDS_COMMIT" ]; then \
        git -C /tmp/blocksds/libs/libnds fetch -q --depth 1 origin "$BLOCKSDS_LIBNDS_COMMIT" && \
        git -C /tmp/blocksds/libs/libnds checkout -q FETCH_HEAD; \
    fi && \
    for patch in /opt/hlds/blocksds-libnds-*.patch; do \
        git -C /tmp/blocksds/libs/libnds apply "$patch" || exit 1; \
    done && \
    cd /tmp/blocksds && \
    for tool in "${BLOCKSDS}"/tools/*; do \
        if [ -d "tools/$(basename "$tool")" ] && [ "$(basename "$tool")" != ndstool ]; then cp -r "$tool/." "tools/$(basename "$tool")/"; fi; \
    done && \
    make -C tools/ndstool -j"${SDK_JOBS}" VERSION_STRING="$BLOCKSDS_VERSION" && \
    make -C tools/ndstool install INSTALLDIR="${BLOCKSDS}/tools/ndstool" && \
    BLOCKSDS=/tmp/blocksds make -C libs -j"${SDK_JOBS}" VERSION_STRING="$BLOCKSDS_VERSION" && \
    BLOCKSDS=/tmp/blocksds make -C sys -j"${SDK_JOBS}" && \
    BLOCKSDS=/tmp/blocksds make -C libs install INSTALLDIR="${BLOCKSDS}/libs" VERSION_STRING="$BLOCKSDS_VERSION" && \
    BLOCKSDS=/tmp/blocksds make -C sys install INSTALLDIR="${BLOCKSDS}/sys" && \
    echo "$BLOCKSDS_VERSION" > "${BLOCKSDS}/version.txt" && \
    rm -rf /tmp/blocksds

# ptexconv, which the converter runs for textures. (The compiler is the
# image's own, at the version it was made with.)
RUN . /opt/hlds/versions.env && \
    sh /opt/hlds/fetch.sh "$PTEXCONV_REPO" "$PTEXCONV_COMMIT" /tmp/ptexconv && \
    mkdir -p "${BLOCKSDSEXT}/ptexconv" && \
    gcc -O2 /tmp/ptexconv/src/*.c -lm -o "${BLOCKSDSEXT}/ptexconv/ptexconv" && \
    cp /tmp/ptexconv/LICENSE "${BLOCKSDSEXT}/ptexconv/" && \
    rm -rf /tmp/ptexconv

# ------------------------------------------- the DSP toolchain, if asked for
FROM base AS teak-0

FROM ${TEAK_LLVM_IMAGE} AS teak-llvm

FROM base AS teak-1
COPY --from=teak-llvm /llvm-teak ${BLOCKSDSEXT}/llvm-teak
RUN . /opt/hlds/versions.env && \
    if [ "$(cat "${BLOCKSDSEXT}/llvm-teak/commit.txt")" != "$TEAK_LLVM_COMMIT" ]; then \
        echo "TEAK_LLVM_IMAGE is not of TEAK_LLVM_COMMIT (versions.env)" >&2; exit 1; \
    fi && \
    "${BLOCKSDSEXT}/llvm-teak/bin/clang" --version && \
    "${BLOCKSDSEXT}/llvm-teak/bin/ld.lld" --version
RUN . /opt/hlds/versions.env && \
    sh /opt/hlds/fetch.sh "$LIBTEAK_REPO" "$LIBTEAK_COMMIT" /tmp/libteak && \
    make -C /tmp/libteak install && \
    rm -rf /tmp/libteak

# ---------------------------------------------------- Nitro Engine Advanced
# (With its sound: the game is built with NEA_MAXMOD.)
FROM teak-${WITH_TEAK} AS dev
ARG WITH_TEAK
ARG NEA_JOBS=4
RUN . /opt/hlds/versions.env && \
    sh /opt/hlds/fetch.sh "$NEA_REPO" "$NEA_COMMIT" /tmp/nitro-engine && \
    make -C /tmp/nitro-engine -f Makefile.blocksds -j"${NEA_JOBS}" install NEA_MAXMOD=1 NEA_TEAK="${WITH_TEAK}" && \
    rm -rf /tmp/nitro-engine

# The wireless: the dswifi fork that also does DS Download Play, installed as
# "dswifi_dl" beside the stock one. (After the engine: nothing of that
# depends on it, and it is the game that links it.)
RUN . /opt/hlds/versions.env && \
    sh /opt/hlds/fetch.sh "$DSWIFI_REPO" "$DSWIFI_COMMIT" /tmp/dswifi && \
    make -C /tmp/dswifi -j"${NEA_JOBS}" && make -C /tmp/dswifi install && \
    rm -rf /tmp/dswifi

# The ROM's build system is this repository's own copy of architectds (found
# through PYTHONPATH once the repository is mounted); what it needs besides
# is here, where any user of the container can read it.
RUN . /opt/hlds/versions.env && python3 -m venv /opt/hlds-venv && \
    /opt/hlds-venv/bin/pip install --no-cache-dir "ninja==${NINJA_VERSION}" "pillow==${PILLOW_VERSION}"
ENV HLDS_VENV=/opt/hlds-venv \
    PYTHONPATH=/work/architectds_nea_mod \
    HOME=/tmp

# (The repository is mounted here, whoever owns it.)
RUN git config --system --add safe.directory /work
WORKDIR /work
CMD ["bash"]

# ------------------------------------- Qt for the converter's window, if asked
# (aqtinstall: the Qt the window needs, 6.8, is newer than many systems'
# own. Widgets and what they stand on only.)
FROM dev AS qt-0

FROM dev AS qt-1
USER root
RUN . /opt/hlds/versions.env && \
    apt-get update && apt-get install -y --no-install-recommends \
        libgl1-mesa-dev libegl1-mesa-dev libxkbcommon-dev libfontconfig1-dev \
        libfreetype6-dev libdbus-1-3 libglib2.0-dev && \
    rm -rf /var/lib/apt/lists/* && \
    python3 -m venv /opt/aqt && \
    /opt/aqt/bin/pip install --no-cache-dir "aqtinstall==${AQT_VERSION}" && \
    /opt/aqt/bin/aqt install-qt linux desktop "${QT_VERSION}" linux_gcc_64 -O /opt/qt && \
    rm -rf /opt/aqt && \
    ln -s "/opt/qt/${QT_VERSION}/gcc_64" /opt/qt/current
ENV HLDS_QT_DIR=/opt/qt/current

FROM qt-${WITH_QT} AS final
