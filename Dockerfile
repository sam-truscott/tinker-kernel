# Tinker Kernel build environment: arm-eabi toolchain (binutils, gcc, newlib woven with the
# Tinker API, gdb), a JDK for Gradle/utilBuilder, host gcc for the unit tests, and QEMU.
#
#   docker build -t tinker-toolchain .
#   docker run --rm -it -v "$PWD":/work tinker-toolchain
#
# The toolchain is installed in /opt/tinker and Gradle is pointed at it (toolchainDir), so
# installTinkerArm run from a mounted checkout reinstalls the Tinker runtime into the image's
# toolchain rather than <repo>/arm-eabi.

ARG DEBIAN_VERSION=trixie

FROM debian:${DEBIAN_VERSION}-slim AS toolchain

RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      automake bison build-essential ca-certificates diffutils file flex libexpat1-dev \
      libgmp-dev libisl-dev libmpc-dev libmpfr-dev libreadline-dev m4 openjdk-21-jdk-headless \
      texinfo xz-utils zlib1g-dev \
 && rm -rf /var/lib/apt/lists/*

ENV GRADLE_USER_HOME=/opt/gradle \
    ORG_GRADLE_PROJECT_toolchainDir=/opt/tinker \
    PATH=/opt/tinker/arm-eabi/bin:$PATH

# Parallel make jobs; defaults to the number of CPUs
ARG JOBS=

WORKDIR /src
COPY gradle gradle
COPY gradlew gradle.properties ./
# Toolchain-only settings and build files, so adding a subproject or changing the compiler flags
# doesn't rebuild the toolchain; the real ones arrive with the final copy
COPY docker/toolchain-settings.gradle settings.gradle
COPY docker/toolchain-build.gradle build.gradle
RUN chmod +x gradlew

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
      org.opencontainers.image.description="Tinker Kernel arm-eabi toolchain, JDK and QEMU"

# The -dev packages pull in the runtime libraries the cross gcc and gdb are linked against
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      build-essential ca-certificates git libexpat1-dev libgmp-dev libisl-dev libmpc-dev \
      libmpfr-dev libreadline-dev openjdk-21-jdk-headless procps qemu-system-arm zlib1g-dev \
 && rm -rf /var/lib/apt/lists/*

COPY --from=toolchain /opt/tinker /opt/tinker
# Pre-fetched Gradle wrapper distribution, so builds don't download it every run
COPY --from=toolchain /opt/gradle/wrapper /opt/gradle/wrapper
COPY docker/README /opt/tinker/README
COPY docker/profile.sh /etc/profile.d/tinker.sh

ENV GRADLE_USER_HOME=/opt/gradle \
    ORG_GRADLE_PROJECT_toolchainDir=/opt/tinker \
    PATH=/opt/tinker/arm-eabi/bin:$PATH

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
                /usr/local/bin/gradle /usr/bin/java; do \
      test -e "$tool" || { echo "missing $tool"; exit 1; }; \
    done \
 && arm-eabi-gcc --version \
 && arm-eabi-gdb --version \
 && qemu-system-arm --version

WORKDIR /work
CMD ["bash"]
