# Everything that tools/networks.py and tools/streaming.py need, on any computer with Docker:
#
#   docker build --file tools/networks.Dockerfile --tag kapc-networks .
#   docker run --rm --init --privileged kapc-networks networks.py
#   docker run --rm --init --privileged kapc-networks streaming.py "3 Mbit"
#
# What comes after the script is part of the name of what to try.
FROM rust:1-slim-trixie AS relay
COPY relay /relay
RUN cargo build --release --manifest-path /relay/Cargo.toml --target-dir /built

FROM debian:trixie AS build
RUN apt-get update && apt-get install --yes --no-install-recommends \
    ca-certificates cmake file g++ git ninja-build pkg-config \
    qt6-base-dev qt6-base-private-dev qt6-declarative-dev qt6-declarative-private-dev \
    qt6-shadertools-dev \
    libatspi2.0-dev libavcodec-dev libavdevice-dev libavfilter-dev libavformat-dev libavutil-dev libswscale-dev \
    libcurl4-openssl-dev libpipewire-0.3-dev libwayland-dev libpulse-dev libsystemd-dev \
    libx11-dev libxcursor-dev libxext-dev libxfixes-dev libxi-dev libxrandr-dev libxss-dev libxtst-dev
COPY . /kapc
# The cache keeps what did not change.
RUN --mount=type=cache,target=/kapc/build \
    cmake --preset release -S /kapc && \
    cmake --build /kapc/build/release --target kaplet kapc-agent && \
    mkdir /programs && \
    cp /kapc/build/release/kaplet/kaplet /kapc/build/release/agent/kapc-agent /programs

FROM build
RUN apt-get install --yes --no-install-recommends \
    conntrack iproute2 iputils-ping nftables procps python3 python3-pil xauth xvfb
COPY --from=relay /built/release/kapc-relay /usr/local/bin/
COPY tools /tools
ENTRYPOINT ["sh", "-c", "script=$1; shift; exec python3 -u /tools/$script /programs /usr/local/bin/kapc-relay \"$@\"", "sh"]
