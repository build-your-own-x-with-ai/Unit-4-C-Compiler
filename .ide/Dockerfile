# Cloud Native Development Environment for nccl-cc
# Single-container mode: code-server installed → IDE and tools in one container
#
# Provides:
#   - gcc (host): compiles nccl-cc itself
#   - riscv64-linux-gnu-gcc: assembles + links RV32 binaries
#   - arm-linux-gnueabihf-gcc: assembles + links ARM binaries
#   - aarch64-linux-gnu-gcc: assembles + links AArch64 binaries
#   - qemu-riscv32 / qemu-arm / qemu-aarch64: user-mode emulators
#   - qemu-system-riscv32: full-system emulator (bare-metal backend)
#   - code-server: WebIDE (triggers CNB single-container mode)
#   - clangd: C/C++ intelligent code completion
#   - gdb-multiarch: multi-architecture debugger
#   - openssh-server: VSCode Remote-SSH support

FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

# ===== System packages =====
RUN apt-get update && apt-get install -y --no-install-recommends \
    # Host C compiler (builds nccl-cc itself)
    build-essential \
    # RISC-V cross-compilation toolchain
    gcc-riscv64-linux-gnu \
    binutils-riscv64-linux-gnu \
    # ARM cross-compilation toolchain
    gcc-arm-linux-gnueabihf \
    binutils-arm-linux-gnueabihf \
    # QEMU user-mode emulators (provides qemu-riscv32 + qemu-arm + qemu-aarch64)
    gcc-aarch64-linux-gnu \
    binutils-aarch64-linux-gnu \
    qemu-user \
    # QEMU full-system emulator for RISC-V bare-metal backend
    qemu-system-misc \
    # Multi-arch debugger (supports RISC-V and ARM)
    gdb-multiarch \
    # C/C++ language server for code intelligence
    clangd \
    # SSH server (for VSCode Remote-SSH client access)
    openssh-server \
    # Development utilities
    git curl wget vim less file ca-certificates \
    && rm -rf /var/lib/apt/lists/*

# ===== code-server (triggers CNB single-container mode) =====
RUN curl -fsSL https://code-server.dev/install.sh | sh

# ===== VSCode extensions =====
RUN code-server --install-extension aixy.cnb-welcome \
    && code-server --install-extension redhat.vscode-yaml \
    && code-server --install-extension llvm-vs-code-extensions.vscode-clangd \
    && code-server --install-extension mhutchie.git-graph \
    && code-server --install-extension waderyan.gitblame

# ===== Environment =====
ENV LANG=C.UTF-8
ENV LANGUAGE=C.UTF-8

# Verify critical tools are available
RUN riscv64-linux-gnu-gcc --version && qemu-riscv32 --version
RUN aarch64-linux-gnu-gcc --version && qemu-aarch64 --version
RUN qemu-system-riscv32 --version

WORKDIR /workspace
