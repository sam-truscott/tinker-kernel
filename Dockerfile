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
COPY . .
RUN chmod +x gradlew

# One stage per layer so a failure late in the build doesn't throw away the earlier stages
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallBintutilsArm
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallGccStage1Arm
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallNewlibArm
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallGccStage3Arm
RUN ./gradlew --no-daemon weaveApiArm
RUN ./gradlew --no-daemon -PCONBUILDS=j${JOBS:-$(nproc)} makeInstallGdbArm

# Writable so the toolchain can be re-woven, and Gradle used, when running as a non-root user
RUN chmod -R a+rwX /opt/tinker /opt/gradle


FROM debian:${DEBIAN_VERSION}-slim

LABEL org.opencontainers.image.source=https://github.com/sam-truscott/tinker-kernel \
      org.opencontainers.image.description="Tinker Kernel arm-eabi toolchain, JDK and QEMU"

# The -dev packages pull in the runtime libraries the cross gcc and gdb are linked against
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      build-essential ca-certificates git libexpat1-dev libgmp-dev libisl-dev libmpc-dev \
      libmpfr-dev libreadline-dev openjdk-21-jdk-headless qemu-system-arm zlib1g-dev \
 && rm -rf /var/lib/apt/lists/*

COPY --from=toolchain /opt/tinker /opt/tinker
# Pre-fetched Gradle wrapper distribution, so builds don't download it every run
COPY --from=toolchain /opt/gradle/wrapper /opt/gradle/wrapper

ENV GRADLE_USER_HOME=/opt/gradle \
    ORG_GRADLE_PROJECT_toolchainDir=/opt/tinker \
    PATH=/opt/tinker/arm-eabi/bin:$PATH

RUN chmod a+rwX /opt/gradle \
 && arm-eabi-gcc --version \
 && arm-eabi-gdb --version \
 && qemu-system-arm --version

WORKDIR /work
CMD ["bash"]
