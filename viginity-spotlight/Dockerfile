# Build the Rust Spotlight binaries in a reproducible container.
FROM rust:1.85-bookworm AS builder

RUN apt-get update && apt-get install -y --no-install-recommends \
    pkg-config \
    libxkbcommon-dev \
    libwayland-dev \
    libx11-dev \
    libxcb1-dev \
    libxrandr-dev \
    libxi-dev \
    libxxf86vm-dev \
    libatk1.0-dev \
    libfontconfig1-dev \
    libdbus-1-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY Cargo.toml Cargo.lock ./
COPY src ./src
RUN cargo build --release --locked

FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
    libxkbcommon0 libwayland-client0 libx11-6 libxcb1 libatk1.0-0 \
    libfontconfig1 libdbus-1-3 ca-certificates \
    && rm -rf /var/lib/apt/lists/*
COPY --from=builder /src/target/release/spotlight /usr/bin/viginity-spotlight
COPY --from=builder /src/target/release/spotlight-daemon /usr/libexec/spotlight-daemon
ENTRYPOINT ["/usr/bin/viginity-spotlight"]
