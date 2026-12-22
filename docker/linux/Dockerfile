# 画面つきのツールを Linux でビルドするイメージ
#
# 土台は steamdev (https://github.com/wamsoft/steamdev) の deckbuild が作る deckbuild-sniper
# (Steam Linux Runtime 3.0 «sniper» SDK。Debian 11 / glibc 2.31)。そこへ、PocketJS の SDK を
# 作るための Rust と bun を足す。使い方は docs/gui.md «Linux でのビルド»。
FROM deckbuild-sniper:latest
ENV RUSTUP_HOME=/opt/rustup CARGO_HOME=/opt/cargo
RUN curl -fsSL -o /tmp/rustup-init https://static.rust-lang.org/rustup/dist/x86_64-unknown-linux-gnu/rustup-init \
 && curl -fsSL https://static.rust-lang.org/rustup/dist/x86_64-unknown-linux-gnu/rustup-init.sha256 | awk '{print $1"  /tmp/rustup-init"}' | sha256sum -c \
 && chmod +x /tmp/rustup-init && /tmp/rustup-init -y --profile minimal --default-toolchain 1.98.1 --no-modify-path && rm /tmp/rustup-init
RUN mkdir -p /tmp/bun && cd /tmp/bun && curl -fsSLO https://github.com/oven-sh/bun/releases/latest/download/bun-linux-x64.zip \
 && curl -fsSL https://github.com/oven-sh/bun/releases/latest/download/SHASUMS256.txt | grep ' bun-linux-x64.zip$' | sha256sum -c \
 && python3 -m zipfile -e bun-linux-x64.zip . && install -m755 bun-linux-x64/bun /usr/local/bin/bun && rm -rf /tmp/bun
ENV PATH=/opt/cargo/bin:$PATH
RUN bun --version && cargo --version
