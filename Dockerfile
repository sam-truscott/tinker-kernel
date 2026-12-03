# Tinker Kernel build environment: arm-eabi toolchain (binutils, gcc, newlib woven with the
# Tinker API, gdb), a JDK for Gradle/utilBuilder, host gcc for the unit tests, and QEMU.
#
#   docker build -t tinker-toolchain .
#   docker run --rm -it -v "$PWD":/work tinker-toolchain
#
# The toolchain is installed in /opt/tinker and Gradle is pointed at it (toolchainDir), so
# weaveApiArm run from a mounted checkout re-weaves the image's libc rather than <repo>/arm-eabi.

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
# are copied just before the stage that reads them, so a change only rebuilds from that point on:
# newlib is built with the Tinker API, so a change to the API sources it copies (the files listed
# in newlib/build.gradle, keep these in step) rebuilds newlib, gcc stage 3 and the weave, but not
# binutils, gcc stage 1 or gdb. Other kernel/base/arch changes, and changes to the root
# settings.gradle or build.gradle, only re-run the weave. The other subprojects are absent until
# the final copy.
COPY binutils binutils
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallBintutilsArm
COPY gcc gcc
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallGccStage1Arm
COPY gdb gdb
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallGdbArm
COPY api/src/api/headers api/src/api/headers
COPY api/src/api/c api/src/api/c
COPY base/src/base/headers/tgt_types.h base/src/base/headers/tgt_types.h
COPY archArm/src/archArm/headers/tgt_mem.h archArm/src/archArm/headers/tgt_mem.h
COPY archArm/src/archArm/headers/arm5/tgt_io.h archArm/src/archArm/headers/arm5/tgt_io.h
COPY newlib newlib
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallNewlibArm
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallGccStage3Arm

# The weave needs the whole tree to build the API libraries
COPY . .
RUN chmod +x gradlew
RUN ./gradlew --no-daemon weaveApiArm

# Writable so the toolchain can be re-woven, and Gradle used, when running as a non-root user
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
                /opt/tinker/arm-eabi/arm-eabi/lib/libc.a /usr/bin/qemu-system-arm \
                /usr/local/bin/gradle /usr/bin/java; do \
      test -e "$tool" || { echo "missing $tool"; exit 1; }; \
    done \
 && arm-eabi-gcc --version \
 && arm-eabi-gdb --version \
 && qemu-system-arm --version

WORKDIR /work
CMD ["bash"]
