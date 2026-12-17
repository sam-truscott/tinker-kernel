# Tinker Kernel build environment: clang, lld, clangd and the LLVM binutils from the prebuilt LLVM release,
# compiler-rt's builtins and newlib built with that clang for each runtime variant (llvmToolchain/variants.sh),
# gdb-multiarch, a JDK for Gradle/utilBuilder and QEMU.
#
#   docker build -t tinker-toolchain .
#   docker run --rm -it -v "$PWD":/work tinker-toolchain
#
# The toolchain is installed in /opt/tinker/llvm and Gradle is pointed at /opt/tinker (toolchainDir).

ARG DEBIAN_VERSION=trixie

FROM debian:${DEBIAN_VERSION}-slim AS llvm-toolchain

# clang is the host compiler newlib's configure wants: libc6-dev and libgcc-14-dev are what it links with
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      ca-certificates cmake libc6-dev libgcc-14-dev make ninja-build openjdk-21-jdk-headless python3 texinfo \
      xz-utils zstd \
 && rm -rf /var/lib/apt/lists/*

ENV GRADLE_USER_HOME=/opt/gradle \
    ORG_GRADLE_PROJECT_toolchainDir=/opt/tinker

WORKDIR /src
COPY gradle/wrapper gradle/wrapper
COPY gradle/downloader.gradle gradle/
COPY gradlew gradle.properties ./
# Toolchain-only settings and build files, so adding a subproject or changing the compiler flags
# doesn't rebuild the toolchain
COPY docker/toolchain-settings.gradle settings.gradle
COPY gradle/toolchain-root.gradle build.gradle
RUN chmod +x gradlew

# Parallel make jobs for newlib; defaults to the number of CPUs (CMake's builds use them all)
ARG JOBS=

# One step per layer, each deleting its downloads and build directories so the layers (and the registry
# cache) hold only what is installed. The LLVM release is a 1.1GB download, so it comes first and only
# reruns when its install script or the llvmToolchain build file changes; the runtimes are rebuilt from
# the step whose sources changed. The Gradle wrapper and the runtimes are made writable, so Gradle can be
# used and the Tinker runtime installed by a non-root user, in the step that creates them: a later chmod
# would copy the files into another layer.
COPY llvmToolchain/build.gradle llvmToolchain/install-llvm.sh llvmToolchain/
RUN ./gradlew --no-daemon :llvmToolchain:installLlvm \
 && rm -f llvmToolchain/*.tar.zst \
 && chmod -R a+rwX /opt/gradle
COPY llvmToolchain llvmToolchain
RUN ./gradlew --no-daemon :llvmToolchain:makeInstallCompilerRt \
 && rm -rf llvmToolchain/*.tar.xz llvmToolchain/src llvmToolchain/build-compiler-rt
COPY newlib newlib
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} :newlib:makeInstallNewlib \
 && rm -rf newlib/*.tar.gz newlib/src/newlib-* newlib/build-llvm \
 && chmod -R a+rwX /opt/tinker/llvm/lib/clang-runtimes


FROM debian:${DEBIAN_VERSION}-slim

LABEL org.opencontainers.image.source=https://github.com/sam-truscott/tinker-kernel \
      org.opencontainers.image.description="Tinker Kernel toolchain (LLVM: clang, lld, compiler-rt, newlib), JDK and QEMU"

# clang needs zlib1g and libstdc++6, and libc6-dev and libgcc-14-dev to build host programs (the unit tests).
# qemu-system-arm provides qemu-system-aarch64 as well. git needs openssh-client for ssh remotes, gnupg for
# signed commits, less for its pager and an editor for commit messages (all of which --no-install-recommends
# would otherwise leave out). gh is the GitHub CLI, for pull requests.
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      ca-certificates gdb-multiarch gh git gnupg less libc6-dev libgcc-14-dev libstdc++6 make nano \
      openjdk-21-jdk-headless openssh-client procps qemu-system-arm zlib1g \
 && rm -rf /var/lib/apt/lists/*

# The checkout is mounted from the host, usually owned by a different user than whoever runs git
# in the container, which git refuses to work in ("dubious ownership") without this
RUN git config --system --add safe.directory '*'

COPY --from=llvm-toolchain /opt/tinker/llvm /opt/tinker/llvm
# Pre-fetched Gradle wrapper distribution, so builds don't download it every run
COPY --from=llvm-toolchain /opt/gradle/wrapper /opt/gradle/wrapper
COPY docker/README /opt/tinker/README
COPY docker/profile.sh /etc/profile.d/tinker.sh

ENV GRADLE_USER_HOME=/opt/gradle \
    ORG_GRADLE_PROJECT_toolchainDir=/opt/tinker \
    PATH=/opt/tinker/llvm/bin:$PATH

# caches/ exists (world-writable) so a named volume mounted over it is usable by a non-root user.
# The tool paths in /opt/tinker/README are checked here so it can't drift from the image.
RUN mkdir -p /opt/gradle/caches \
 && chmod a+rwX /opt/gradle /opt/gradle/caches \
 && ln -s /opt/gradle/wrapper/dists/gradle-*-bin/*/gradle-*/bin/gradle /usr/local/bin/gradle \
 && echo '[ -n "$PS1" ] && cat /opt/tinker/README' >> /etc/bash.bashrc \
 && for tool in /opt/tinker/llvm/bin/clang /opt/tinker/llvm/bin/ld.lld /opt/tinker/llvm/bin/llvm-ar \
                /opt/tinker/llvm/bin/llvm-ranlib /opt/tinker/llvm/bin/llvm-nm /opt/tinker/llvm/bin/llvm-objcopy \
                /opt/tinker/llvm/bin/llvm-objdump /opt/tinker/llvm/bin/llvm-readelf /opt/tinker/llvm/bin/llvm-size \
                /opt/tinker/llvm/bin/llvm-strip /opt/tinker/llvm/bin/llvm-addr2line /opt/tinker/llvm/bin/clangd \
                /opt/tinker/llvm/bin/arm-unknown-none-eabi.cfg /opt/tinker/llvm/bin/aarch64-unknown-none-elf.cfg \
                /opt/tinker/llvm/lib/clang-runtimes/multilib.yaml \
                /opt/tinker/llvm/lib/clang-runtimes/arm-none-eabi/armv6_soft/lib/libc.a \
                /opt/tinker/llvm/lib/clang-runtimes/arm-none-eabi/armv7a_soft/lib/libc.a \
                /opt/tinker/llvm/lib/clang-runtimes/arm-none-eabi/armv7a_hard_neon/lib/libc.a \
                /opt/tinker/llvm/lib/clang-runtimes/aarch64-none-elf/aarch64/lib/libc.a \
                /opt/tinker/llvm/lib/clang-runtimes/aarch64-none-elf/aarch64/include/stdio.h \
                /opt/tinker/llvm/lib/clang-runtimes/aarch64-none-elf/aarch64_nofp/lib/libclang_rt.builtins.a \
                /usr/bin/gdb-multiarch /usr/bin/qemu-system-arm /usr/bin/qemu-system-aarch64 /usr/bin/git /usr/bin/ssh \
                /usr/bin/gh /usr/local/bin/gradle /usr/bin/java; do \
      test -e "$tool" || { echo "missing $tool"; exit 1; }; \
    done \
 && clang --version \
 && ld.lld --version \
 && gdb-multiarch --version \
 && qemu-system-arm --version \
 && qemu-system-aarch64 --version \
 && gh --version

# Compiles and links for every runtime variant and checks their floating point (docker/llvm-smoke-test.sh)
COPY docker/llvm-smoke-test.sh scripts/fpu-instructions.awk scripts/fpu-instructions-aarch64.awk /tmp/llvm-smoke-test/
RUN bash /tmp/llvm-smoke-test/llvm-smoke-test.sh /tmp/llvm-smoke-test \
 && rm -rf /tmp/llvm-smoke-test

WORKDIR /work
CMD ["bash"]
