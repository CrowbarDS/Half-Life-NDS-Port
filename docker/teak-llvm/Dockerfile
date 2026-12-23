# The compiler for the DSi's DSP (the teak-llvm fork), built once and kept as
# an image of its own, which docker/Dockerfile copies it from: it is clang, an
# hour of work, and seldom changes, while the rest of docker/ often does.
#
#   . docker/versions.env
#   docker build docker/teak-llvm --build-arg TEAK_LLVM_COMMIT="$TEAK_LLVM_COMMIT" \
#       -t "ghcr.io/crowbards/half-life-nds-port-teak-llvm:$TEAK_LLVM_COMMIT"
#
# .github/workflows/toolchain-image.yml does that when there is none of that
# commit yet. Its tag is the commit alone: a change to this file that must
# reach the image needs the published one deleted first.

# (The system docker/Dockerfile starts from: the programs run on its
# libraries.)
ARG BLOCKSDS_IMAGE=skylyrac/blocksds:slim-v2.0.2@sha256:4beb24adee65fcf352df5c9740ddab752b675fca36868508f325645e6509adb2

FROM ${BLOCKSDS_IMAGE} AS build
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential g++ cmake ninja-build git ca-certificates python3 && \
    rm -rf /var/lib/apt/lists/*
ARG TEAK_LLVM_REPO=https://github.com/Warioware64/teak-llvm.git
ARG TEAK_LLVM_COMMIT
# (How many compilers at once: each can take a gigabyte and more. And this
# LLVM is older than the compiler here, which no longer brings in <cstdint>.)
ARG TEAK_JOBS=4
RUN test -n "$TEAK_LLVM_COMMIT" && \
    git init -q /tmp/teak-llvm && cd /tmp/teak-llvm && \
    git fetch -q --depth 1 "$TEAK_LLVM_REPO" "$TEAK_LLVM_COMMIT" && \
    git checkout -q FETCH_HEAD && \
    PREFIX=/llvm-teak CXXFLAGS="-include cstdint" JOBS="${TEAK_JOBS}" \
        ./build-teak.sh configure build install && \
    cp llvm/LICENSE.TXT /llvm-teak/ && \
    echo "$TEAK_LLVM_COMMIT" > /llvm-teak/commit.txt && \
    rm -rf /tmp/teak-llvm

FROM scratch
COPY --from=build /llvm-teak /llvm-teak
