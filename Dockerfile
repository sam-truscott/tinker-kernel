# Tinker Kernel build environment: arm-eabi and aarch64-elf toolchains (binutils, gcc, newlib, gdb;
# for arm-eabi newlib is woven with the Tinker API), a JDK for Gradle/utilBuilder, host gcc for the
# unit tests, and QEMU.
#
#   docker build -t tinker-toolchain .
#   docker run --rm -it -v "$PWD":/work tinker-toolchain
#
# The toolchains are installed in /opt/tinker and Gradle is pointed at it (toolchainDir), so
# installTinkerArm run from a mounted checkout reinstalls the Tinker runtime into the image's
# toolchain rather than <repo>/arm-eabi, and installTinkerAArch64 does the same for aarch64-elf.

ARG DEBIAN_VERSION=trixie

FROM debian:${DEBIAN_VERSION}-slim AS toolchain-base

RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      automake bison build-essential ca-certificates diffutils file flex libexpat1-dev \
      libgmp-dev libisl-dev libmpc-dev libmpfr-dev libreadline-dev m4 openjdk-21-jdk-headless \
      texinfo xz-utils zlib1g-dev \
 && rm -rf /var/lib/apt/lists/*

ENV GRADLE_USER_HOME=/opt/gradle \
    ORG_GRADLE_PROJECT_toolchainDir=/opt/tinker

WORKDIR /src
COPY gradle gradle
COPY gradlew gradle.properties ./
# Toolchain-only settings and build files, so adding a subproject or changing the compiler flags
# doesn't rebuild the toolchain; the real ones arrive with the final copy
COPY docker/toolchain-settings.gradle settings.gradle
COPY docker/toolchain-build.gradle build.gradle
RUN chmod +x gradlew


# The aarch64-elf toolchain is its own stage so it builds in parallel with arm-eabi and neither
# invalidates the other's layers. Same layering as arm-eabi below, including the Tinker runtime last.
FROM toolchain-base AS toolchain-aarch64

ENV PATH=/opt/tinker/aarch64-elf/bin:$PATH

# Parallel make jobs; defaults to the number of CPUs
ARG JOBS=

COPY binutils binutils
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallBintutilsAArch64
COPY gcc gcc
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallGccStage1Aarch64
COPY gdb gdb
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallGdbAArch64
COPY newlib newlib
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallNewlibAArch64
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallGccStage3Aarch64
RUN find /opt/tinker/aarch64-elf/bin /opt/tinker/aarch64-elf/libexec /opt/tinker/aarch64-elf/aarch64-elf/bin \
      -type f -perm -u+x -exec sh -c 'file -b "$1" | grep -q "^ELF" && strip --strip-unneeded "$1"' _ {} \;
# The runtime install needs the whole tree to build the API libraries (only the aarch64-elf toolchain is on PATH here)
COPY . .
RUN chmod +x gradlew
RUN ./gradlew --no-daemon installTinkerAArch64

# Writable so the Tinker runtime can be reinstalled when running as a non-root user
RUN chmod -R a+rwX /opt/tinker


FROM toolchain-base AS toolchain

ENV PATH=/opt/tinker/arm-eabi/bin:$PATH

# Parallel make jobs; defaults to the number of CPUs
ARG JOBS=

# One stage per layer so a failure late in the build doesn't throw away the earlier stages. Sources
# are copied just before the stage that reads them, so a change only rebuilds from that point on.
# newlib is stock and knows nothing about Tinker, so the toolchain layers only change with the
# toolchain build files; the Tinker runtime (libtinker.a, crt0.o, headers, default link specs) is
# installed last, so any kernel/API change only re-runs that. The other subprojects are absent
# until the final copy. newlib is built for every multilib of gcc (the hard-float ones are what the Pi 2
# newlib example links), which is why gcc stage 1 is configured with the same multilib list as stage 3, and the
# runtime is installed beside the hard-float libc.a as well as the default one.
COPY binutils binutils
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallBintutilsArm
COPY gcc gcc
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallGccStage1Arm
COPY gdb gdb
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallGdbArm
COPY newlib newlib
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallNewlibArm
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallGccStage3Arm
# The host executables (cc1, gdb, ...) carry debug info that is most of the toolchain's size;
# only the ELF executables are stripped, never the arm-eabi libraries
RUN find /opt/tinker/arm-eabi/bin /opt/tinker/arm-eabi/libexec /opt/tinker/arm-eabi/arm-eabi/bin \
      -type f -perm -u+x -exec sh -c 'file -b "$1" | grep -q "^ELF" && strip --strip-unneeded "$1"' _ {} \;

# The runtime install needs the whole tree to build the API libraries
COPY . .
RUN chmod +x gradlew
RUN ./gradlew --no-daemon installTinkerArm

# Writable so the Tinker runtime can be reinstalled, and Gradle used, when running as a non-root user
RUN chmod -R a+rwX /opt/tinker /opt/gradle


FROM debian:${DEBIAN_VERSION}-slim

LABEL org.opencontainers.image.source=https://github.com/sam-truscott/tinker-kernel \
      org.opencontainers.image.description="Tinker Kernel arm-eabi and aarch64-elf toolchains, JDK and QEMU"

# The -dev packages pull in the runtime libraries the cross gcc and gdb are linked against.
# qemu-system-arm provides qemu-system-aarch64 as well. git needs openssh-client for ssh remotes,
# gnupg for signed commits, less for its pager and an editor for commit messages (all of which
# --no-install-recommends would otherwise leave out). gh is the GitHub CLI, for pull requests.
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      build-essential ca-certificates gh git gnupg less libexpat1-dev libgmp-dev libisl-dev libmpc-dev \
      libmpfr-dev libreadline-dev nano openjdk-21-jdk-headless openssh-client procps qemu-system-arm \
      zlib1g-dev \
 && rm -rf /var/lib/apt/lists/*

# The checkout is mounted from the host, usually owned by a different user than whoever runs git
# in the container, which git refuses to work in ("dubious ownership") without this
RUN git config --system --add safe.directory '*'

COPY --from=toolchain /opt/tinker /opt/tinker
COPY --from=toolchain-aarch64 /opt/tinker/aarch64-elf /opt/tinker/aarch64-elf
# Pre-fetched Gradle wrapper distribution, so builds don't download it every run
COPY --from=toolchain /opt/gradle/wrapper /opt/gradle/wrapper
COPY docker/README /opt/tinker/README
COPY docker/profile.sh /etc/profile.d/tinker.sh

ENV GRADLE_USER_HOME=/opt/gradle \
    ORG_GRADLE_PROJECT_toolchainDir=/opt/tinker \
    PATH=/opt/tinker/arm-eabi/bin:/opt/tinker/aarch64-elf/bin:$PATH

# caches/ exists (world-writable) so a named volume mounted over it is usable by a non-root user.
# The tool paths in /opt/tinker/README are checked here so it can't drift from the image.
RUN mkdir -p /opt/gradle/caches \
 && chmod a+rwX /opt/gradle /opt/gradle/caches \
 && ln -s /opt/gradle/wrapper/dists/gradle-*-bin/*/gradle-*/bin/gradle /usr/local/bin/gradle \
 && echo '[ -n "$PS1" ] && cat /opt/tinker/README' >> /etc/bash.bashrc \
 && for tool in /opt/tinker/arm-eabi/bin/arm-eabi-gcc /opt/tinker/arm-eabi/bin/arm-eabi-gdb \
                /opt/tinker/arm-eabi/arm-eabi/lib/libc.a /opt/tinker/arm-eabi/arm-eabi/lib/libtinker.a \
                /opt/tinker/arm-eabi/arm-eabi/lib/thumb/v7-a+simd/hard/libc.a \
                /opt/tinker/arm-eabi/arm-eabi/lib/thumb/v7-a+simd/hard/libtinker.a \
                /opt/tinker/arm-eabi/arm-eabi/lib/thumb/v7-a+simd/hard/crt0.o /usr/bin/qemu-system-arm \
                /opt/tinker/aarch64-elf/bin/aarch64-elf-gcc /opt/tinker/aarch64-elf/bin/aarch64-elf-gdb \
                /opt/tinker/aarch64-elf/bin/aarch64-elf-ld /opt/tinker/aarch64-elf/aarch64-elf/lib/libc.a \
                /opt/tinker/aarch64-elf/aarch64-elf/lib/libtinker.a /opt/tinker/aarch64-elf/aarch64-elf/lib/crt0.o \
                /opt/tinker/aarch64-elf/aarch64-elf/include/stdio.h /usr/bin/qemu-system-aarch64 /usr/bin/git /usr/bin/ssh /usr/bin/gh \
                /usr/local/bin/gradle /usr/bin/java; do \
      test -e "$tool" || { echo "missing $tool"; exit 1; }; \
    done \
 && arm-eabi-gcc --version \
 && arm-eabi-gdb --version \
 && aarch64-elf-gcc --version \
 && aarch64-elf-gdb --version \
 && qemu-system-arm --version \
 && qemu-system-aarch64 --version \
 && gh --version

WORKDIR /work
CMD ["bash"]
