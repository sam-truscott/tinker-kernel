Tinker Hybrid Kernel
===================

Hybrid Kernel written in C and assembly.

## Supported targets
### ARM
- Raspberry Pi
- Raspberry Pi 2

### AArch64 (Pi 4 runs on real hardware; Pi 3 QEMU only)
- Raspberry Pi 3 and 4: `armRaspPi3` and `armRaspPi4` boot to EL1 on QEMU, turn the MMU and the caches on, install the exception vectors, create the kernel process and run threads at EL0 that make system calls (the self-tests do, and the shell starts); user threads can use FP/SIMD (switched lazily, as on the 32-bit ports), and the userland apps (hello world, newlib, memory permissions, floating point) build for AArch64 and run on QEMU (see "AArch64 userland"). The Pi 3 takes timer and UART interrupts through the BCM2835 interrupt controller, so it schedules with the system timer and alarms, and the Pi 4 does the same through the GIC-400 and the ARM generic timers. The port is complete as far as QEMU can check it, and the Pi 4 kernel boots to the shell and runs every AArch64 app on a real Pi 4 (debug and release, caches on); the Pi 3 has not run on hardware, see "Real hardware checklist"

# License

MIT - see LICENSE

# Overview

I've worked on & off on this hybrid kernel for the last few years to help my understanding in operating systems.

Tinker is:
* Limited - it's an RTOS Kernel so that's the idea
* In development
* Single-core at present
* Written from a clean slate (excluding bits of boot-code from sel4 and osdev) from trail and error. Mostly error.

He is my hobby. The aim is to keep it simple enough for anyone to understand and therefore also
be simple enough to port and possibly even verify. I used to try and read the Linux Kernel but got lost. The aim of Tinker is to be easy to read so it's easy to learn what's going on.

# Quickstart

This builds the Raspberry Pi 4 kernel (AArch64) with the hello world and newlib apps and runs it in QEMU, then on a real Pi 4 ("On a real Pi 4" below).

	# Check out the repo, then download the published toolchain image from GitHub Container Registry
	docker pull ghcr.io/sam-truscott/tinker-kernel-toolchain:latest

	# Start an interactive shell in the image, with the checkout mounted at /work and owned by your user
	docker run --rm -it --user "$(id -u):$(id -g)" -v "$PWD":/work ghcr.io/sam-truscott/tinker-kernel-toolchain:latest

	# In the shell started above: build the Pi 4 debug kernel
	./gradlew armRaspPi4DebugExecutable

	# Build the AArch64 hello world and newlib apps. installTinkerAArch64 puts the Tinker runtime (libtinker, crt0)
	# in the image's aarch64-elf toolchain; it is a reinstall in an image that was built with it
	./gradlew installTinkerAArch64 elfLoaderTestTinkerArmAArch64DebugExecutable elfNewlibAArch64TestDebugExecutable

	# Build the kernel image builder app
	cd utilBuilder && ./gradlew --no-daemon packageJar && cd ..

	# Package the kernel and the apps as kernel8.img, the name the Pi 3 and 4 firmware loads
	java -jar utilBuilder/build/libs/utilBuilder-bin-1.0.0.jar kernel8.img aarch64-elf small \
	  bspRaspberryPi/build/exe/armRaspPi4/debug/armRaspPi4 \
	  elfLoaderTest/build/exe/elfLoaderTest/tinkerArmAArch64/debug/elfLoaderTest \
	  elfNewlibTest/build/exe/elfNewlibAArch64Test/debug/elfNewlibAArch64Test

	# Run it against qemu (the shell prompt is "Tinker Shell: Ready"; leave QEMU with Ctrl-A then X)
	qemu-system-aarch64 -kernel kernel8.img -machine raspi4b -serial stdio -display none -no-reboot

The debug kernel runs its self-tests first (see "AArch64 boot (Pi 3 and 4)"), then the apps print `hello world` and `hello world from newlib` and the kernel shell starts. `-machine raspi3b` and `armRaspPi3` give the Pi 3. The other AArch64 apps (memory permissions, floating point) are listed under "AArch64 userland".

## On a real Pi 4

`kernel8.img` from the steps above is the whole kernel: put it on a FAT formatted SD card that has the Raspberry Pi firmware boot files (`start4.elf`, `fixup4.dat`, `bcm2711-rpi-4-b.dtb` and the `overlays` directory), and add these lines to `config.txt`:

	enable_uart=1
	dtoverlay=disable-bt

The console is the PL011 on GPIO 14 (TX) and 15 (RX), so connect a 3.3 V USB serial adapter and open it at 115200 baud, 8N1. `disable-bt` gives the PL011 to the header; without it the Pi 4's console is on the mini UART and nothing is printed. A debug build prints (the timestamps are seconds since the counter was reset, which is about when the kernel started):

	Tinker v0.6dev: Raspberry Pi 4, EL1
	Counter at entry: ...
	MMU and caches on, vectors at FFFFFFFFFFFF0000
	... the exception, EL0 and timer self-tests passing, then the apps' output
	Tinker Shell: Ready

For a release build with every AArch64 app (the hello world, newlib, memory permission, shared page, floating point and undefined instruction apps), build the apps and the release kernel, then package the `release` paths. `-PexceptionSelfTest` puts the self-tests back in the release kernel; leave it off for a plain `-Os` build:

	scripts/build-aarch64-apps.sh
	./gradlew armRaspPi4ReleaseExecutable -PexceptionSelfTest

	java -jar utilBuilder/build/libs/utilBuilder-bin-1.0.0.jar kernel8.img aarch64-elf small \
	  bspRaspberryPi/build/exe/armRaspPi4/release/armRaspPi4 \
	  elfLoaderTest/build/exe/elfLoaderTest/tinkerArmAArch64/release/elfLoaderTest \
	  elfNewlibTest/build/exe/elfNewlibAArch64Test/release/elfNewlibAArch64Test \
	  elfNxTest/build/exe/elfWriteCodeAArch64Test/release/elfWriteCodeAArch64Test \
	  elfNxTest/build/exe/elfExecHeapAArch64Test/release/elfExecHeapAArch64Test \
	  elfNxTest/build/exe/elfSharedPageAArch64Test/release/elfSharedPageAArch64Test \
	  elfFpTest/build/exe/elfFpAArch64Test/release/elfFpAArch64Test \
	  elfFpTest/build/exe/elfFpProcessAArch64Test/release/elfFpProcessAArch64Test \
	  elfFpTest/build/exe/elfFpProcessLateAArch64Test/release/elfFpProcessLateAArch64Test \
	  elfFpTest/build/exe/elfUndefinedAArch64Test/release/elfUndefinedAArch64Test

The output has `hello world`, `hello world from newlib`, `malloc test passed`, `fp test passed (hardware)`, `nx-test: shared page ok` (the code written system call: it runs a word the app wrote), the Nx apps' deliberate faults (`nx-test: writing to code` then a data abort and `Fatal Fault: process: elfWriteCodeAArch64Test`, `nx-test: running code from the heap` then an instruction abort and `Fatal Fault: process: elfExecHeapAArch64Test`), `fp-trap-test: passed v0-v31` with its timer preemption and early and late process passes, `undef-test: executing` then `Fatal Fault: process: elfUndefinedAArch64Test`, and `Tinker Shell: Ready`; those `Fatal Fault` lines are the apps being aborted as intended. The thread-exit app (`elfFpExitAArch64Test`) must be the only app in its image, as in `scripts/boot-aarch64-kernels.sh`, which has the app list and the expected lines. On a Pi 4 the debug kernel reaches `Tinker Shell: Ready` in about 0.9 s (0.5 s of it the timer self-test's sleep) and the release one in about 0.15 s.

## Pi 1 and Pi 2 (32-bit ARM)

The same steps with the `arm-eabi` toolchain (it is on the image's `PATH` as well), for the Pi 2 and its hello world (no libc) and newlib apps with hardware floating point:

	./gradlew armRaspPi2DebugExecutable elfLoaderTestTinkerArm6DebugExecutable elfNewlibHwFpTestDebugExecutable
	java -jar utilBuilder/build/libs/utilBuilder-bin-1.0.0.jar kernel.img arm-eabi small \
	  bspRaspberryPi/build/exe/armRaspPi2/debug/armRaspPi2 \
	  elfLoaderTest/build/exe/elfLoaderTest/tinkerArm6/debug/elfLoaderTest \
	  elfNewlibTest/build/exe/elfNewlibHwFpTest/debug/elfNewlibHwFpTest
	qemu-system-arm -bios kernel.img -machine raspi2b -serial stdio -display none -no-reboot

The Pi 1 kernel is `armRaspPiDebugExecutable`, `bspRaspberryPi/build/exe/armRaspPi/debug/armRaspPi`, `elfNewlibTest` (software floating point) instead of `elfNewlibHwFpTest` and `-machine raspi1ap`. A 32-bit image is loaded with `-bios`, an AArch64 one with `-kernel`. The other apps (memory permissions, floating point; the thread-exit check, `elfFpExitTest`/`elfFpExitNeonTest`, must be the only app in its image) are built and packaged with the exact commands and expected output in `scripts/local-verify.sh`, which mirrors what CI runs.

## VS Code

There's a VS Code .devcontainer setup attached, so get out the image, point at it, off you go. You can run debug it via qemu in the "terminal" window.

# Features

* Processes & Threads with a priority based pre-emptive scheduler
* Semaphores
* Shared Memory
* Pipes
* Timers
* Clock
* Floating point (VFP/NEON, and FP/SIMD on AArch64) for user threads, switched lazily

# Building

Gradle is used as the build system. It can build debug and release versions of either the parts
(which are static libraries) or executables

For example, to build an individual target use:

    ./gradlew armRaspPi2DebugExecutable armRaspPi2ReleaseExecutable
	
# Unit Tests

Unit tests can be enabled at compile time to run at kernel initialisation - this ensures they run on the target
and with the target compiler as opposed to the host compiler. However, for debugging purposes a host variant is provided.

    ./gradlew hostTestDriverDebugExecutable
	
You'll need a gcc available on the PATH for this to build.

The host driver also runs tests of code the kernel's own tests can't reach (`hostTestDriver/src/hostTestDriver/c/test_*.c`): the ARM memory type attributes (`arm_mmu_memory.h`), the BCM2835 interrupt controller and timer drivers and the GIC-400 driver, those against a block of memory standing in for their registers, and the generic timer's tick conversions.
	
# Toolchains

GCC is the compiler used by default.

## Building the toolchain

I've added gradle tasks to build a stage-3 gcc compiler with support for C and C++.

You'll need the following (and possibly more) dependencies (for mingw mingw-w64-x86_64-toolchain is a good start)

* gcc
* g++ (aka gcc-g++)
* make
* automake
* diffutils
* texinfo
* libgmp-dev
* libmpc-dev
* libmpfr-dev
* libisl-dev
* tar
* libiconv
* libiconv-dev
* flex
* m4
* bison
* expat
* zlib1g-dev
* readline
* libreadline-dev

Then execute:

    PATH=$PATH:~/git/tinker-kernel/arm-eabi/bin
    ./gradlew makeInstallBintutilsArm makeInstallGccStage1Arm makeInstallNewlibArm makeInstallGccStage3Arm installTinkerArm makeInstallGdbArm

    PATH=$PATH:~/git/tinker-kernel/aarch64-elf/bin
    ./gradlew makeInstallBintutilsAArch64 makeInstallGccStage1Aarch64 makeInstallNewlibAArch64 makeInstallGccStage3Aarch64 makeInstallGdbAArch64

You should then have toolchains in `arm-eabi` and `aarch64-elf`. To install them elsewhere pass `-PtoolchainDir=/some/dir` (they then go in `/some/dir/arm-eabi` and `/some/dir/aarch64-elf`); keep passing it so `installTinkerArm` updates the same toolchain.

newlib is built stock, but for every multilib of gcc (`--enable-multilib`; gcc stage 1 is given the same `--with-multilib-list=aprofile` as stage 3 so that newlib sees the list). `arm-eabi/arm-eabi/lib/libc.a` is the soft-float one the Pi 1 links and e.g. `lib/thumb/v7-a+simd/hard/libc.a` is the hard-float one the Pi 2 newlib example links (`arm-eabi-gcc -print-multi-lib` lists them, `arm-eabi-gcc <flags> -print-file-name=libc.a` shows the one a set of flags selects; gcc searches the multilib directory first and falls back to `lib/`). The multilib build adds a few minutes and about 100 MB. Tinker's part of the C runtime lives in `libtinker/` (newlib's system call stubs over the Tinker API, and `crt0`). `installTinkerArm` builds it and installs `libtinker.a`, `crt0.o` (ld refuses to link soft-float and hard-float objects together, so it is built a second time with `-mfloat-abi=hard`, platform `tinkerArm7Hard`, and that copy is installed beside each hard-float `libc.a` the Pi 2 can select; a multilib directory that doesn't exist, i.e. a toolchain built before newlib was multilib, is skipped), the API headers and a gcc `specs` file that adds `-ltinker` to the default link, so `arm-eabi-gcc` links a newlib program with no extra flags (the kernel and its tests build with `-nostdlib` and are unaffected). It is the only step to redo when the Tinker API changes.

aarch64-elf is the same: stock newlib (a single `lp64` multilib, `--disable-multilib` throughout), then `installTinkerAArch64` (`libtinker/install-tinker-aarch64.sh`) installs `libtinker.a`, `crt0.o`, the headers and the `specs` file the same way, built from `archAArch64` (it replaces the old `weaveApiAarch64`, which patched the Tinker objects into `libc.a`). The AArch64 userland apps run on QEMU (see "AArch64 userland"). The `Dockerfile` runs `installTinkerAArch64` in its aarch64-elf stage now, but the published image was built before that, so it has no Tinker runtime for aarch64-elf until it is rebuilt and republished.

## Docker image

The `Dockerfile` builds the arm-eabi toolchain above (including `installTinkerArm` and gdb) and the stock aarch64-elf toolchain (binutils, gcc, newlib, gdb; its own build stage, so the two build in parallel and cache separately) into `/opt/tinker`, along with a JDK, host gcc and `qemu-system-arm` (which also provides `qemu-system-aarch64`), so the kernel, test programs and utilBuilder can be built and run under QEMU without building the toolchain. GitHub Actions builds it natively for amd64 and arm64 and publishes a multi-arch `ghcr.io/sam-truscott/tinker-kernel-toolchain` when the toolchain build files or the Tinker API (`api`, `base`, `archArm`, `archAArch64`, `libtinker`) change on master (a PR that touches them builds the image without publishing it); the Dockerfile installs the Tinker runtime last so such a change reuses the cached binutils, gcc stage 1, gdb, newlib and gcc stage 3 layers.

    docker build -t tinker-toolchain .        # or: docker pull ghcr.io/sam-truscott/tinker-kernel-toolchain
    docker run --rm -it -v "$PWD":/work tinker-toolchain
    ./gradlew armRaspPi4DebugExecutable       # inside the container

Inside the container `toolchainDir` is already set to `/opt/tinker`. The Tinker runtime is installed as it was when the image was built; after changing the API run `./gradlew installTinkerArm` (it only changes the container, not the image). The container runs as root, so add `--user "$(id -u):$(id -g)"` to keep build outputs owned by you.

Each interactive shell prints where the tools are (`/opt/tinker/README`, from `docker/README`).

## VS Code dev container

`.devcontainer/devcontainer.json` uses the published image (to build it locally instead, see the comment in that file) and needs Docker plus the Dev Containers extension. From WSL, open the repo with Remote-WSL first and then "Reopen in Container", so the checkout stays on the WSL filesystem.

- Runs as a non-root `vscode` user remapped to your UID, so build outputs in the checkout stay owned by you.
- The Gradle cache is kept in the `tinker-gradle-caches` volume across container rebuilds.
- `.vscode/c_cpp_properties.json` has Pi 4 (AArch64), Pi 2 and Pi 1 IntelliSense configurations using the image's `aarch64-elf-gcc` and `arm-eabi-gcc` (these paths only exist inside the container).
- `.vscode/tasks.json` builds the Pi 4 debug kernel (the default build task), packages it as `kernel8.img` and runs it in QEMU (the quickstart above, building utilBuilder first). The Pi 2 build and run tasks are still there.
- `.vscode/launch.json` "Debug Pi 4 kernel in QEMU" builds and packages the kernel, starts QEMU halted waiting for gdb on port 1234 with the serial console in the task terminal, attaches `aarch64-elf-gdb`, and stops QEMU when debugging ends. "Debug Pi 2 kernel in QEMU" does the same with `arm-eabi-gdb`.

## Continuous integration

`.github/workflows/build.yml` ("Build and boot in QEMU") runs on every PR and push to master, inside the published toolchain image. It builds the Pi 1 and Pi 2 kernels (debug and release) and the AArch64 ones, checks they are soft-float (`scripts/check-kernel-soft-float.sh`), runs the host unit tests, builds the test apps (hello world, newlib, memory permissions, floating point; see "Floating point") and utilBuilder, then packages each kernel with the apps and boots it in QEMU, passing once the console shows the lines each app prints (for example `hello world`, `hello world from newlib`, `malloc test passed`, `fp-trap-test: ... passed`) without a panic or a `FAILED` line. The AArch64 side is in the same job: `scripts/build-aarch64-apps.sh` installs the AArch64 runtime and builds the AArch64 apps (debug and release; "AArch64 userland"), and `scripts/boot-aarch64-kernels.sh` boots the Pi 3 and Pi 4 kernels on QEMU (`raspi3b`, `raspi4b`), debug and release with and without the self-tests, alone (passing on the self-test lines and the shell prompt), with all the apps and with the FP exit app alone. A ruleset on master requires this one check before a PR can be merged.

The AArch64 steps install the runtime into the image's toolchain themselves, so they work with the published image before it has been rebuilt with `installTinkerAArch64` (after which the install is a reinstall). The image rebuilds when a change to `Dockerfile`, `docker/`, `archAArch64`, `libtinker` or the other paths in `.github/workflows/toolchain-image.yml` reaches master.

The boot check can be run locally (e.g. in the dev container) on a packaged image:

    scripts/qemu-boot-test.sh kernel.img raspi2b 60 ': hello world$' 'hello world from newlib' 'malloc test passed'

`scripts/local-verify.sh` runs the whole workflow (kernels, soft-float checks, host unit tests, apps, packaging and the QEMU boots: each kernel with the whole app set, then each kernel again with only the app that checks threads ending as the FPU owner, see Floating point) and prints `ALL PASSED` at the end. Run it from a login shell so the cross-compilers are on `PATH`.

# Loading / Packaging

The packager will create a binary image with the kernel followed by user-land processes or servers:

 bootstrap
  - kernel >\
  - (setup) |
  - service<| (i.e. filesystem)
  - service<| (i.e. block access for sata)
  - service<| (i.e. tcp/ip stack)
  - service</ (i.e. hardware device driver)

The intention is that the kernel is started by firmware or bootloader like u-boot.

## Packaging Builds

The utilBuilder program can be used to package the kernel and user-land services and programs.

We need to tell it the output file 'kernel.img', the format 'arm-eabi' and endianness 'small', the kernel ELF and then a list of all the user-land process ELFs (which can be empty).

Firstly, utilBuilder must be built. It's a separate Gradle build (JDK 11 or newer) with its own wrapper:

    cd utilBuilder
    ./gradlew packageJar

This produces `build/libs/utilBuilder-bin-1.0.0.jar`, which includes its dependencies.

Then build the kernel and the test 'hello world' program and package them:

    # Execute from inside the tinker directory
    ./gradlew armRaspPi2DebugExecutable elfLoaderTestTinkerArm6DebugExecutable

    java -jar utilBuilder/build/libs/utilBuilder-bin-1.0.0.jar kernel.img arm-eabi small \
        bspRaspberryPi/build/exe/armRaspPi2/debug/armRaspPi2 \
        elfLoaderTest/build/exe/elfLoaderTest/tinkerArm6/debug/elfLoaderTest

This will generate a 'kernel.img' file in the current directory with the Raspberry Pi 2 kernel and one userland ELF - the hello world.
Use `bspRaspberryPi/build/exe/armRaspPi/debug/armRaspPi` for the Pi 1 kernel.

The image is the kernel as a raw binary (from 0x8000, where the Pi firmware loads 'kernel.img') followed by an application table at the word aligned end of the kernel (`__text_end`):

* word 0: bytes from the start of the table to the end of the last application (0 if there are none)
* for each application: a word with the offset of its ELF from the start of the table, then its name in 32 bytes (the file name, cut to 31 characters, zero padded)
* a final word of 0

Applications are page aligned in the image. At start-up the kernel loads each ELF as a process named after its file and starts its memory pool after the last application.

To boot the image in QEMU it must be loaded at 0x8000 like the Pi firmware does, so use `-bios`, not `-kernel` (`-kernel` places a raw image at 0x10000):

    qemu-system-arm -bios kernel.img -machine raspi2b -serial stdio -display none -no-reboot

The app prints `hello world` and exits. The kernel shell's `procs` command lists running processes; apps are named after their file.

The AArch64 kernels are packaged the same way, with `aarch64-elf` as the architecture and `kernel8.img` as the name the Pi 3 and 4 firmware loads (at 0x80000). QEMU loads a raw AArch64 image given with `-kernel` at the same address (`-bios` doesn't work for it). Applications follow the kernel as on the 32-bit ports (see "AArch64 userland"); the kernel alone:

    java -jar utilBuilder/build/libs/utilBuilder-bin-1.0.0.jar kernel8.img aarch64-elf small \
        bspRaspberryPi/build/exe/armRaspPi3/debug/armRaspPi3
    qemu-system-aarch64 -kernel kernel8.img -machine raspi3b -serial stdio -display none -no-reboot

# AArch64 boot (Pi 3 and 4)

`armRaspPi3` and `armRaspPi4` share the boot code (`boot_aarch64.S`), the linker script (`linker64.ld`) and `bsp_aarch64.c`; `bsp_pi3.c` and `bsp_pi4.c` give the UART address (`0x3F201000` and `0xFE201000`) and the board's interrupt controller, timers and clock (see 'AArch64 interrupts and timers'). The boot code:

* parks every core but core zero (`wfi`)
* drops to EL1 from EL3 (QEMU's `raspi3b` and `raspi4b` start there) or from EL2 (where the Pi firmware starts the kernel), with debug, SError, IRQ and FIQ masked, and starts at EL1 if it is already there; the lower level is AArch64 and non-secure
* writes `SCTLR_EL1` so the MMU and caches are off (all memory is then device memory, where an unaligned access faults: hence `-mstrict-align`, which stays on, see "Arch: the AArch64 data cache"), sets the stack and zeroes bss
* calls `kernel_boot`, whose `bsp_initialise` masks interrupts, starts the PL011 UART as the console, prints the banner, installs the exception vectors (`ivt_initialise`) and turns the MMU on (see 'AArch64 memory'), then calls `tgt_initialise` (which traps FP/SIMD, see 'Floating point')

The kernel then does what the 32-bit one does: `kernel_initialise` creates the kernel process and its idle thread, `bsp_setup` creates the UART device and moves `TTBR0_EL1` to the kernel process's table, and `kernel_main` makes a test syscall and the call that loads the first thread. The kernel process's threads and every other process's run at EL0, with `svc #0` for system calls (number in `x8`, parameters in `x0` to `x6`, result in `x0`, nothing else changes) and one kernel stack, the 8KB boot stack, for every exception: the kernel is single core and doesn't pre-empt itself, so nothing stays on it between exceptions.

On both boards the first scheduler tick (100ms after the load thread call) starts the first thread, and the shell reads the UART's interrupt. A release build boots to the shell. A debug build, or a release one built with `-PexceptionSelfTest`, runs the self-tests below first. On QEMU:

    java -jar utilBuilder/build/libs/utilBuilder-bin-1.0.0.jar kernel8.img aarch64-elf small \
        bspRaspberryPi/build/exe/armRaspPi3/debug/armRaspPi3
    qemu-system-aarch64 -kernel kernel8.img -machine raspi3b -serial stdio -display none -no-reboot

(the image has to be packaged: the kernel reads the application table that follows its text, which a bare ELF doesn't have). Use `-machine raspi4b` and `armRaspPi4` for the Pi 4. `linker64.ld` keeps the section order of the 32-bit `linker.ld`, with `.text` last (`.boot` is at its start) so the application table can follow `__text_end`.

# AArch64 memory

`bsp_aarch64_initialise` turns the MMU and the caches on before the exception self-test. `aarch64_mmu.c` (in `archAArch64`) maps a `mem_section` into long-descriptor translation tables behind the same `tgt_map_memory` interface as the 32-bit port. The geometry is a 4KB granule and 39 bit virtual addresses (`T0SZ` and `T1SZ` 25) in three levels: a level 1 entry covers 1GB and always leads to a table, a level 2 entry covers 2MB and is a table or a 2MB block, and a level 3 entry is a 4KB page. `aarch64_map_memory` uses a block where the virtual and real addresses are both 2MB aligned and the section covers it, and pages otherwise, and takes the tables from the process's pool (`mem_alloc_aligned`, never malloc). A mapping fails with `PARAMETERS_INVALID` if it is outside the 512GB of `TTBR0` (or the window below), if the real address is past 4GB (`TCR_EL1.IPS` is 0, 32 bit physical addresses, enough for all the RAM and peripherals mapped so far), or if it would replace a different mapping (the 32-bit port overwrites a page); mapping the same thing again is fine, but then a failure leaves what was mapped (the old entries can't be told from the new ones), and `tgt_unmap_memory` unmaps whatever is in the section's range, so the clean-up after a refused map unmaps the mapping in the way. If it runs out of memory it unmaps what it had mapped, as `arm_map_memory` does, and `aarch64_unmap_memory` splits a block that is only partly in the section.

The descriptor and attribute building is pure and is in `mmu/aarch64_mmu_memory.h`, with host tests (`test_aarch64_mmu_memory.c`). `MAIR_EL1` has one device attribute (index 0, Device-nGnRE, for `MMU_DEVICE_MEMORY` and any unknown type) and one normal attribute (index 1, write-back, for RAM). The permissions are the 32-bit port's model as AP, UXN and PXN: `MMU_USER_ACCESS` memory is user mode's and the kernel can't run it (PXN), `MMU_KERNEL_ACCESS` memory is the kernel's and user mode can't run it (UXN), `MMU_ALL_ACCESS` is both, and what isn't `READ_EXECUTE` or `READ_WRITE_EXECUTE` can't be run. PXN and UXN are per entry, so the 32-bit port's PXN-per-megabyte bookkeeping isn't needed. AArch64 has no 'no access', so `MMU_NO_ACCESS` and `MMU_NO_PRIVILEGE` clear the access flag, which faults on any use. Every mapping is process specific (`nG`) and there are no ASIDs, so the TLBs are all invalidated (`TLBI VMALLE1`) when the table in `TTBR0_EL1` changes.

A process's page table is its level 1 table, in `TTBR0_EL1`. As on 32-bit, the kernel runs at the physical addresses it was linked at and uses real addresses as pointers, so `process_create` maps RAM kernel-only at its own addresses in every process's table. That is why `TTBR1_EL1` isn't the kernel's: it only has a 2MB window at the top of the address space (`0xFFFFFFFFFFE00000`) for the vector page. The window's three tables are static and shared by every process, so a section there is written without allocating, mapping it again is fine, a different one is refused (all or nothing), and a process unmapping it does nothing.

The boot page table (`bsp_aarch64_enable_mmu`, with its tables in a 64KB pool in bss: 44KB is the least that works) maps:

* RAM from the kernel image (`__kernel_start`, `0x80000`) up to 32MB, kernel-only, read-write-execute (the boot table only; see below for the processes'). Nothing below it is mapped, so a null pointer faults. `bsp_get_usable_memory_end` is 32MB - 1 and `kernel_initialise` maps the same 32MB, as on the 32-bit ports
* the UART's page as device memory, kernel-only
* the vector page at `TGT_VECTOR_PAGE_ADDRESS` (`0xFFFFFFFFFFFF0000`), kernel-only, read-execute

The boot code has already cleaned and invalidated the data cache by set and way (`aarch64_cache_clean_invalidate_all`, before its first store: the firmware leaves its contents unknown, and a dirty line written back later would land on the kernel's own data), then `aarch64_enable_mmu` writes `MAIR_EL1`, `TCR_EL1`, `TTBR0_EL1` and `TTBR1_EL1`, invalidates the TLBs and the instruction cache, and sets `SCTLR_EL1.M`, `C` and `I` (`UCI` stays clear: EL0 does no cache maintenance, it asks the kernel, see "Arch: the AArch64 data cache"), and `aarch64_vec_use_high_vectors` rewrites `VBAR_EL1` with the virtual address of the vector page (until then it holds the physical one, which is identity mapped, so an exception in between is still reported). The table walks are write-back and inner shareable (`TCR_EL1` IRGN, ORGN and SH), as the tables are ordinary cached RAM.

`bsp_setup` then replaces the boot table with the kernel process's (`aarch64_set_translation_table_base`), and `tgt_prepare_context` does the same whenever a thread of another process is loaded. The kernel process's threads run at EL0, so `kernel_initialise` maps its RAM `MMU_ALL_ACCESS`, read-write-execute. AArch64 doesn't allow that to work: EL1 can't run a page that EL0 can write, whatever `PXN` says. `tgt_map_memory` therefore maps such a section with `aarch64_map_user_ram`, which makes the kernel's code (`__api` to `__text_end`) read-execute for both levels and the rest of the section read-write and never executable. Other processes get RAM kernel-only, as `process_create` asks, with their own sections and the API section (user read-execute) over it; `tgt_initialise_process` unmaps the identity ones first, because `aarch64_map_memory` doesn't replace a mapping.

# AArch64 exceptions

`aarch64_vectors.S` (in `archAArch64`) is the vector table: 16 entries of 128 bytes (current level on SP0 and on SPx, lower level AArch64 and AArch32, each with sync, IRQ, FIQ and SError) in a page of their own, `.vector_page` in `linker64.ld`. An entry makes room on the stack for a `tgt_context_t` frame (272 bytes: `x0` to `x30`, `SP_EL0`, `ELR_EL1` and `SPSR_EL1`, with its size and offsets checked by `_Static_assert` in `aarch64_context.h`), saves `x0` and `x1`, and branches to common code in the same page, which saves the rest and calls `aarch64_vec_dispatch(context, vector)` with the frame in `x0` and the vector number in `x1`. The page has no absolute references except the literal that holds the address of that C function, so it works wherever it is mapped. When the handler returns the frame is restored (so a handler can change `pc` to skip an instruction) and the stub does `eret`. `aarch64_thread_context_t` is the frame plus the `fp_block_t`, as on 32-bit ARM.

`ivt_initialise` (in `bsp_aarch64.c`) writes `VBAR_EL1` with the page's physical address and installs the BSP's handler; the BSP moves `VBAR_EL1` to the page's kernel-only virtual address (`TGT_VECTOR_PAGE_ADDRESS`) once the MMU is on. The handler decodes `ESR_EL1` (`aarch64_esr.h`: the class and the fault address for aborts) and prints one line:

    Exception: data abort, current level SPx sync (esr 96000007, far 0, pc 9E660, lr 9E65C, pstate 600003C5, frame 81F60)

`ESR_EL1` and `FAR_EL1` are read before anything else in the handler. Every exception is taken with IRQ, FIQ and SError masked, so nothing can overwrite them, and the kernel never unmasks anything while it handles one (only the `eret` back to EL0 does), so a nested exception can't either. Then the handler routes the exception:

* an SVC (from EL0, or from EL1 once the interrupt controller exists, as `kernel_main`'s calls are) goes to the kernel's syscall handler, and the result is written to `x0` of the frame
* FP/SIMD use from EL0 (class `0x07`) goes to `int_fpu_trap_interrupt`, which gives the thread the registers (see "Floating point (VFP / NEON)") and returns to retry the instruction; it is handled before the exception is printed, as it is not a fault
* any other synchronous exception from EL0 (a data or instruction abort, an undefined instruction, `brk`) goes to `int_fatal_program_error_interrupt`, which stops the process and carries on with the next thread
* an IRQ (from EL0, or from EL1, which the kernel only has unmasked if some code there did it) goes to `int_handle_external_vector`, which runs the interrupt controller's handler and then the scheduler, so it may switch threads (see 'AArch64 interrupts and timers')
* anything else panics: a fault in the kernel is a bug, and FIQ and SError are never wanted. FIQ is masked on entry to every exception (and the handler asserts it); `PSTATE.A` stays masked, so an SError is never taken while the kernel runs

The frame a thread returns with is built by `tgt_load_context` with `SPSR` forced to EL0t, AArch64, with debug, SError and IRQ unmasked (so a tick pre-empts it) and FIQ masked (only the condition flags are kept from what was saved), so a thread's frame can't return anywhere else.

A debug build also runs two self-tests (the build defines `AARCH64_EXCEPTION_SELFTEST`; a release build has them with `-PexceptionSelfTest`). Before `tgt_initialise` the first raises an SVC, an undefined instruction (`udf`), a data abort (a load from address 0, which must be a translation fault as nothing is mapped below the kernel) and a read of `FPCR` with `CPACR_EL1.FPEN` clear (which must trap at EL1 too: the kernel never uses FP/SIMD), and the handler skips each one. The second (`bsp_aarch64_el0test.c`) runs after the kernel process exists: a thread of the kernel process starts six processes at EL0, one at a time, and the handler checks each result. One makes a system call with seven parameters, and the others each do something that must fault: read kernel memory, write to a read-only page, run a data page, read the vector page and execute an undefined instruction. The three memory faults must be permission faults at the address it expects. A last test of three threads of the kernel process checks FP/SIMD switching (see "Floating point (VFP / NEON)"). The six test processes have a priority each, one below the one before, so a tick can't change their order. On both boards a third self-test (`bsp_aarch64_timertest.c`) checks the tick and alarms (see 'AArch64 interrupts and timers'). A wrong result is a kernel panic naming the test:

    Tinker v0.6dev: Raspberry Pi 3, EL1
    MMU on, vectors at FFFFFFFFFFFF0000
    Self-test: raising SVC
    Exception: SVC, current level SPx sync (esr 56000000, far 0, pc 9E990, lr 9E98C, pstate 600003C5, frame 81F60)
    Self-test: raising undefined instruction
    Exception: undefined instruction, current level SPx sync (esr 2000000, far 0, pc 9E99C, lr 9E99C, pstate 600003C5, frame 81F60)
    Self-test: raising data abort
    Exception: data abort, current level SPx sync (esr 96000007, far 0, pc 9E9B0, lr 9E9AC, pstate 600003C5, frame 81F60)
    Self-test: raising FP/SIMD access
    Exception: FP/SIMD access, current level SPx sync (esr 1fe00000, far 0, pc 9E9C4, lr 9E9C4, pstate 600003C5, frame 81F60)
    Exception self-test passed
    Exception: data abort from a lower level, lower level AArch64 sync (esr 9200000f, far 9C008, pc 9D040, lr 9D170, pstate 0, frame 81F40)
    Fatal Fault: process: el0_read_kernel	 thread: main
    Real PC: 9d040
    Exception: data abort from a lower level, lower level AArch64 sync (esr 9200004f, far 9D04C, pc 9D054, lr 9D170, pstate 0, frame 81F40)
    Fatal Fault: process: el0_write_read_only	 thread: main
    ...
    EL0 self-test passed
    Fatal Fault: process: el0_undefined	 thread: main
    Real PC: 9d0a0
    Timer self-test passed (slept 21223 us for 20 ms, 500722 us for 500 ms)
    Tinker Shell: Starting...

# AArch64 interrupts and timers

The Pi 3's `bsp_pi3.c` (`bsp_aarch64_board_setup`, called from `bsp_setup` once the kernel process exists) sets up the same devices as `bsp_pi2.c`, with the BCM2835 drivers the 32-bit ports use (`driverSocBcm2835`, 64-bit clean):

* the interrupt controller at `0x3F00B000` (`bcm2835_intc_create`), installed with `int_install_isr`
* the system timer at `0x3F003000`: timer 1 is the scheduler tick (`SCHEDULER_HERTZ`, 10, so 100ms; armed by `bsp_enable_schedule_timer`) and timer 3 is the alarm manager's, with the 1MHz counter as the system clock. Timers 0 and 2 are the GPU's. The ARM generic timer is not used (decision 7 of the plan)
* the UART's interrupt (`INTERRUPT_VC_UART`), which the shell reads input through

The Pi 4's `bsp_pi4.c` does the same with a GIC-400 and the core's ARM generic timers (`driverIntcGic400` and `driverTimerArmGeneric`; the BCM2711's peripherals are at `0xFE000000`):

* the GIC-400 (`gic400_intc_create`, with the distributor at `0xFF841000` and the CPU interface at `0xFF842000`): every interrupt is off, has one priority and the shared ones target core 0; the causes are the GIC's interrupt IDs. `get_cause` reads the acknowledge register (which acknowledges it) and the end of interrupt is written after the handler has run, as `intc_handle` does. The interrupt groups are left as the firmware set them
* the physical timer (private interrupt 30) is the scheduler tick and the virtual timer (27) the alarm manager's; both are 64 bit compares against the counter, so there is no wrap-around handling. The clock is the physical counter (`CNTPCT_EL0`) at the frequency in `CNTFRQ_EL0` (62.5MHz on QEMU, 54MHz on a Pi 4 whose firmware sets it). The boot code gives EL1 the physical counter and timer (`CNTHCTL_EL2`) and zeroes `CNTVOFF_EL2`
* the UART's interrupt: shared peripheral interrupt 121, ID 153

Deviation from decision 7 (agreed with the user): QEMU 10.0's `raspi4b` has the BCM2835 system timer's registers at `0xFE003000` but never raises its interrupts at the GIC (its legacy interrupt controller is left unconnected: checked by programming a compare and tracing the GIC, which never saw an interrupt), so the system timer's tick could not be tested; the generic timer's are wired to the GIC (the physical timer's private interrupt 30 and the virtual timer's 27, confirmed with the GIC trace). On a real Pi 4 the system timer's interrupts do reach the GIC (shared peripheral interrupts 96 to 99).

Each page is mapped as device memory into the kernel process by `kernel_device_map_memory` (a failure is a `kernel_assert`, as on 32-bit), before any other process exists so that each one gets it kernel-only at the same address. The kernel process's threads can reach them too, as they can on the 32-bit ports. The interrupt controller's IRQ reaches core 0 through the ARM local peripherals (`0x40000000`), whose reset value routes the GPU's interrupts to core 0 (QEMU's `raspi3b` and `raspi2b` do the same); nothing there is written, so a real Pi 3 depends on the firmware leaving it alone (untested).

An IRQ is taken from EL0 on the lower level AArch64 vector (DAIF is clear in a thread's frame except FIQ) and goes through `bsp_aarch64_vec_handler` to `int_handle_external_vector`, which asks the controller which cause fired, runs its timer, device or pipe, and then the scheduler. Everything stays masked while the kernel handles it, as for any exception. The scheduler tick's callback does nothing: the interrupt manager runs the scheduler after every interrupt, so a switch in the callback too (as `bsp_pi.c` and `bsp_pi2.c` do) is a second switch for the same tick, which for two threads of the same priority switches straight back. The first tick starts the first thread: `kernel_main`'s load thread call arms the timer and the idle thread's wait-for-interrupt system call sleeps in `wfi` inside the kernel, which an interrupt wakes although it is masked, and the return to EL0 takes it.

The self-test (`bsp_aarch64_timertest.c`, with the other self-tests, on both boards) starts three threads of the kernel process below the others in priority: two workers of equal priority that never block, each holding a pattern in `v0`-`v31` and checking it again and again, and a higher priority monitor that sleeps for 20ms and then for five ticks. Each sleep must last at least as long as it was asked to by the clock, both workers must have got CPU time during the five ticks (equal priorities only share the CPU if the tick pre-empts) and no worker may see its registers change, wherever the tick falls. It prints `Timer self-test passed (...)` with what the clock measured, or `Timer self-test FAILED: ...` and the reason.

`scripts/boot-aarch64-kernels.sh` builds the AArch64 kernels and apps, packages each kernel as `kernel8.img` and boots it on QEMU (`raspi3b`, `raspi4b`), debug and release, with and without the self-tests, alone and with the apps; CI and `scripts/local-verify.sh` run it.

# AArch64 userland

The apps build for the `tinkerArmAArch64` platform as separate components, named like the 32-bit ones with `AArch64` before `Test` (so the 32-bit components and their output paths are unchanged): `elfLoaderTest` (the no libc hello world, platform `tinkerArmAArch64`), `elfNewlibAArch64Test`, `elfWriteCodeAArch64Test`, `elfExecHeapAArch64Test`, `elfSharedPageAArch64Test`, `elfFpAArch64Test`, `elfFpProcessAArch64Test`, `elfFpProcessLateAArch64Test`, `elfFpExitAArch64Test` and `elfUndefinedAArch64Test`. They need `installTinkerAArch64`, which installs `libtinker.a` and `crt0.o` into the aarch64-elf toolchain (the Docker image does that once it has been rebuilt):

    ./gradlew installTinkerAArch64 elfLoaderTestTinkerArmAArch64DebugExecutable elfNewlibAArch64TestDebugExecutable \
        elfWriteCodeAArch64TestDebugExecutable elfExecHeapAArch64TestDebugExecutable elfSharedPageAArch64TestDebugExecutable \
        elfFpAArch64TestDebugExecutable elfUndefinedAArch64TestDebugExecutable
    java -jar utilBuilder/build/libs/utilBuilder-bin-1.0.0.jar kernel8.img aarch64-elf small \
        bspRaspberryPi/build/exe/armRaspPi3/debug/armRaspPi3 \
        elfLoaderTest/build/exe/elfLoaderTest/tinkerArmAArch64/debug/elfLoaderTest \
        elfNewlibTest/build/exe/elfNewlibAArch64Test/debug/elfNewlibAArch64Test
    qemu-system-aarch64 -kernel kernel8.img -machine raspi3b -serial stdio -display none -no-reboot

* The kernel is built `-mgeneral-regs-only`; user code isn't. A component that passes `-march=armv8-a+fp+simd` (the newlib and FP apps) gets the compiler's FP/SIMD, and `build.gradle` then leaves `-mgeneral-regs-only` off. Hard-float is the only ABI on AArch64.
* The apps link with `-Wl,-z,max-page-size=4096`: the AArch64 linker's default maximum page size is 64KB, which would pad and align the segments to 64KB rather than the 4KB pages the kernel maps.
* Binary level `lib` dependencies are linked before a source set's own, so each app declares api, base, then `archAArch64` in that order.
* libtinker's system call stubs use newlib's types (`ssize_t`, `size_t`, `off_t`, `ptrdiff_t`); an `int` return would leave the top half of `x0` undefined for a 64-bit caller.
* The AArch64 FP apps use all of `v0`-`v31` (128 bits each), `FPCR` and `FPSR` (`fp_test_common.h`). Their asm has no clobber list on purpose: naming `v8`-`v15` would make gcc save and restore the callee-saved registers around it, which zeroes them on return and looks like the kernel losing them.
* The permission apps print the aborts they cause (`esr 9200004f` writing to code, `esr 8200000f` running from the heap), each followed by `Fatal Fault: process: <app>`, which is the expected output.
* `scripts/check-app-float.sh` accepts an AArch64 ELF but only for `hard` (an AArch64 app is always hard-float): `soft` would decode the strings the linker script puts in the executable segment as FP/SIMD instructions.
* `scripts/boot-aarch64-kernels.sh` boots debug kernels with the debug apps and release kernels with the release apps, on both boards, and boots the exit test app alone (it has to be the only app, as on the 32-bit ports). The self-tests run at `BOOT_APP_PRIORITY + 64` and above (`BSP_AARCH64_SELFTEST_PRIORITY`) so they finish before the apps run: they count exits and faults by sequence, not by process.
* Checked on QEMU (`raspi3b`, `raspi4b`) (QEMU does not model the caches) and, for the Pi 4 only, on a real board (debug and release, caches on). See "Issues / TODO" for what is not covered.

# Hello World (no C library)

The following is an example process that can be loaded into the kernel.

    ./gradlew elfLoaderTestTinkerArm6ReleaseExecutable

We can check the layout of the process with objdump.

    arm-eabi-objdump -x elfLoaderTest/build/exe/elfLoaderTest/tinkerArm6/release/elfLoaderTest

To load the elf it needs to be packaged into the kernel image with utilBuilder (see above) or loaded via a syscall from another process (such as an init process).

# Hello World (newlib C library)

A hello world that uses newlib's printf, then checks malloc, realloc and free work on the kernel's sbrk:

    ./gradlew elfNewlibTestDebugExecutable

Package `elfNewlibTest/build/exe/elfNewlibTest/debug/elfNewlibTest` with utilBuilder (see above) to run it.
It needs the toolchain's Tinker runtime built from the current Tinker API (`makeInstallNewlibArm installTinkerArm`).

# Memory permissions

Every mapping is no-execute (XN) unless it asks for execute: `READ_EXECUTE` / `READ_WRITE_EXECUTE` (`MMU_` in the kernel, `MEM_` in the user API). The kernel's RAM, the vector page and the syscall API page are executable; heap, stacks, shared memory and devices never are.

The loader maps each ELF `PT_LOAD` segment from its flags (R, RW, RX, RWX), so a segment marked RWX is allowed to be written then run. Segments sharing a 4K page get the union of their permissions, so link code and data on separate pages (see `elfNewlibTest`'s linker script) to keep read + execute and read + write apart.

On ARMv7 (Pi 2) a megabyte with user-only code is also marked PXN so the kernel can't run it; mapping kernel and user-only code in one megabyte is refused. ARMv6 (Pi 1) has no PXN. The kernel's identity map of RAM is still executable in every process, so user memory can still be run by the kernel through its physical address.

`elfNxTest` has the apps the QEMU boot test uses to check this: one writes to its code, one runs code from its heap (both must be aborted without a kernel panic) and one has code and data in the same page (it must run).

# Floating point (VFP / NEON)

User threads can use the FPU on the Pi 1 (ARM1176, VFPv2, `d0`-`d15`), Pi 2 (Cortex-A7, VFPv4 + NEON, `d0`-`d31`) and Pi 3 and 4 (AArch64, `v0`-`v31`, see "On AArch64" below). The kernel itself never uses it.

* Lazy switching: `FPEXC.EN` is clear after boot and on every switch to a thread that doesn't own the FPU. Its first VFP/NEON instruction takes the undefined-instruction trap, which saves the previous owner's registers, **zeroes every register and `FPSCR`**, loads the thread's own saved state and records it as `fp_owner` (`kernel/.../process/fp_block.c`), then retries the instruction. A thread that is already the owner is just re-enabled. So a thread's first use always sees zeros, never another thread's or process's values (zeroing happens on every ownership change).
* The state of a thread is an `fp_block_t` (`d0`-`d31`, `FPSCR`, `FPEXC`, `FPINST`, `FPINST2`) allocated with its context from the process's pool: `arm_thread_context_t` is the exception frame (`tgt_context_t` layout, first member) followed by the FP block, so the exception stack frame and the context switch copy are unchanged. A thread that ends while it is `fp_owner` clears it in `thread_exit` (nothing is ever saved into freed memory).
* The register count (16 or 32) is detected at boot. It is only logged with the `TARGET` debug flag set (`FPU: vfp, 32 double registers`, or `FPU: none`); the kernel prints nothing without a debug flag, so the QEMU boots don't check the line (the FP test apps show the count: `d0-d31` only passes on the Pi 2).
* An undefined instruction taken in a privileged mode panics. In user code there is no instruction decoding: the trap enables the FPU and retries, so a real undefined instruction costs one extra trap and then aborts the process as before.
* The kernel is built soft-float (`-mfloat-abi=soft`), which lazy switching relies on: `scripts/check-kernel-soft-float.sh` disassembles the kernels and fails if a VFP/NEON instruction (or `cp10`/`cp11` access) appears outside `arm_fpu_*`. It sees ARM and Thumb-2 code, and fails if objdump is missing, the disassembly is empty or no FPU instruction is found inside `arm_fpu_*` (a blind check).
* `elfNewlibTest` is the Pi 1 build with software floating point (no VFP/NEON instruction anywhere), linked against the toolchain's default soft-float newlib/libgcc/libtinker. `elfNewlibHwFpTest` is the same sources built for the Pi 2 with the **hard-float ABI** (`-march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard`, the `tinkerArm7Hard` platform): arguments and results of `double`/`float` go in VFP registers, and gcc links the hard-float multilib of newlib, libgcc and libtinker (`arm-eabi/lib/thumb/v7-a+simd/hard/`, see the toolchain section above). Each prints `fp test passed (software|hardware)`; `scripts/check-app-float.sh soft|hard|hardabi` checks which one an ELF is (`hardabi` also needs `Tag_ABI_VFP_args: VFP registers` and the link map to show crt0, libc and libtinker coming from a `/hard/` multilib directory, not the soft-float fallback in `lib/`). The other FP test apps (`elfFp*Test`) are still `-mfloat-abi=softfp` and don't link libc. Thread stacks start 8-byte aligned (AAPCS), which `printf` of a double needs.

On AArch64 (Pi 3 and 4) it is the same policy with the AArch64 mechanics (`aarch64_fpu.c`, `aarch64_fpu.S`):

* `CPACR_EL1.FPEN` is 0 (trapped, for EL1 as well) unless the thread that runs owns the registers, when it is 3 (`tgt_fpu_disable`/`tgt_fpu_enable`, with an `isb`). The trap is an exception of class `0x07` from EL0, which the BSP handler recognises (`bsp_aarch64_is_fp_trap`, before the exception is printed) and `int_fpu_trap_interrupt` answers with `fp_owner_acquire`: save the previous owner's `v0`-`v31`, `FPCR` and `FPSR`, load the thread's own, and return to retry the instruction. `tgt_fpu_is_access_trap` reads the class from `ESR_EL1`, which is still the syndrome of this exception because the handler runs with everything masked. The kernel never uses FP/SIMD, so the same trap at EL1 is a panic (the exception self-test checks that it is taken).
* `fp_block_t` has its own layout on AArch64 (`archAArch64`'s `tgt_mem.h` defines `FP_BLOCK_FPCR_FPSR`, which `fp_block.h` switches on): `v0`-`v31` as 128 words, then `fpcr` and `fpsr`. The 32-bit layout is as before. A new thread's block is zero. `fp_owner_acquire` loads the thread's own block over the registers, so (as on 32-bit) no value of the previous owner survives, including the one left in the registers by a thread that ended as the owner. `tgt_fpu_zero` (a zero block load, there for the shared contract) is redundant on AArch64 because of that.
* `aarch64_fpu_*` is the name of everything that touches a vector register or `FPCR`/`FPSR`. `scripts/check-kernel-soft-float.sh` also checks the AArch64 kernels (with `aarch64-elf-objdump` and `scripts/fpu-instructions-aarch64.awk`: an `f*` mnemonic, or an operand that is a vector or FP register or `FPCR`/`FPSR`, outside `aarch64_fpu_*` fails it), by default when they have been built.
* The last step of the EL0 self-test switches `v0`-`v31`, `FPCR` and `FPSR` between three threads (described in `bsp_aarch64_el0test.c`). Checked on QEMU `raspi3b` and `raspi4b` (debug, and release with `-PexceptionSelfTest`) and on a real Pi 4 (debug).
* `CPACR_EL1.FPEN` covers EL0 and EL1 together, so the kernel using FP/SIMD while an owner thread is in a system call would not trap; the soft-float check is what keeps the kernel from doing so. CI runs that check on the AArch64 kernels too (and `scripts/boot-aarch64-kernels.sh` on the ones with the self-tests).

The apps and checks (all packaged and booted by `scripts/local-verify.sh` and the CI workflow; `fp-trap-test: FAILED` fails a boot) are for the 32-bit ports; the AArch64 builds of `elfFpTest`, `elfFpProcessTest`, `elfFpProcessLateTest`, `elfFpExitTest` and `elfUndefinedTest` (`v0`-`v31`, see "AArch64 userland") are booted by `scripts/boot-aarch64-kernels.sh` and print `v0-v31` in place of the register range:

* `elfFpTest` (Pi 1 and Pi 2, `d0`-`d15`) and `elfFpNeonTest` (Pi 2, `d0`-`d31`, same source): two threads at the same priority fill every register and `FPSCR` with their own patterns. They check first use reads zero, that the patterns survive switches caused by sleeping, that compiler generated arithmetic held in registers is exact, and the same again while *busy* (no sleep or yield) so every switch is the scheduler's timer tick (equal priority threads are round-robined each tick while more than one is ready, `SCHEDULER_HERTZ`, 100 ms; the app counts the switches it saw and fails if there are none).
* `elfFpExitTest` (Pi 1, `d0`-`d15`) and `elfFpExitNeonTest` (Pi 2, `d0`-`d31`, same source): eight threads in a row fill every register and end while still owning the FPU, each made as soon as the last one is gone, while the main thread keeps its own values. Each new thread must read zeros (it would not if the dead owner were left in `fp_owner` and the thread were made in its freed memory, the allocator hands back the same sizes in the same order), and the main thread must get its values back. A stale owner is only visible while nothing else uses the FPU in between, so this app is **booted alone** (one extra boot per kernel in `local-verify.sh` and the workflow) and does not depend on timing: with `fp_owner_release` skipped in `thread_exit` it fails on every boot of both machines and both build types (checked 10 times each). The same release is checked by `test_thread_exit_while_owner` in the host tests (the first assertion to fail with the release skipped).
* `elfFpProcessTest` + `elfFpProcessLateTest` (VFP) and `elfFpProcessNeonTest` + `elfFpProcessNeonLateTest` (NEON, Pi 2) are two processes from one source (the Pi 1 image gets the VFP pair, the Pi 2 the NEON pair). The early one fills every register with a pattern from its process id, keeps checking it while the timer tick switches it out, and ends owning the FPU; the late one first sleeps so it normally starts after that, and must read zero in every register and `FPSCR` on its first use. The lines say when each one used the FPU first and ended, so the order can be read from the log.
* `elfUndefinedTest` executes an undefined instruction and must be aborted.
* What the boot checks do not prove: `elfFpProcessLateTest` starts after a fixed 6 s delay and does not itself assert that the early process has ended (the log's first-use/end times show it). The early process's "switches" can be caused by threads that don't use the FPU, so `elfFpTest` (whose threads both use the FPU and only switch on the tick) is the primary preemption check. The exit-while-owner boot check depends on the allocator handing the freed block back to the next thread; the host test (`test_thread_exit_while_owner`, which asserts the new thread got the dead thread's block) is the deterministic gate. `int_fpu_trap_interrupt` is covered by a host test (`test_fpu_trap_interrupt`).
* `kernelTests` (the unit tests run on the host only, `UNIT_TESTS` is not defined for the Pi builds, with the recording `tgt_fpu_*` stubs of `hostTestDriver`) cover the `fp_owner` bookkeeping, the acquire/switch call order and the thread/process exit paths.

Not done yet:

* AArch64 apps: no soft-float style check (`scripts/check-app-float.sh` only offers `hard`), and the apps' FP/SIMD use passed on a real Pi 4 (debug) but is untested on a Pi 3
* Hard-float ABI: done for the Pi 2 newlib example only. The toolchain image has to be rebuilt and republished from the commit that made newlib multilib before CI can build that app (a PR with it can't go green before then, see `FP_PLAN.md`, "Hard-float notes"). Still softfp: the `elfFp*Test` apps (they don't link libc; the Pi 1 variants would need a hard-float libtinker for `arm/v5te/hard`, which isn't installed). The kernel stays soft-float
* Only QEMU (`raspi1ap`, `raspi2b`) has run any of this; a real Pi is untested, including whether the secure world leaves CP10/CP11 accessible to the kernel (`NSACR`) on a Pi 2
* The `FPEXC.EX`/`FP2V` path (saving `FPINST`/`FPINST2`) is untested because QEMU never sets those bits. What is done: `FPEXC` is read (with `FPINST`/`FPINST2`) before any register store and set to `EN` only before every register store or load, so a pending VFP11 exception left by one thread can't bounce a kernel `stc`/`ldc` into a panic; the thread that owns the pending exception is ended at its next VFP instruction instead (no software exception handling). The instruction order is checked in the disassembly only
* Pi 2 multicore: there is a single `fp_owner`, so other cores would need their own owner and the registers would have to be saved when a thread moves cores
* No instruction decoding in the trap (see above)

# Real hardware checklist

The `armRaspPi4` debug and release kernels have run on a real Pi 4 with every AArch64 app except the thread-exit one (hello world, newlib, the memory permission apps including the shared page, floating point and the undefined instruction app), with the caches on: with `enable_uart=1` and `dtoverlay=disable-bt` in `config.txt` and a terminal at 115200 baud it boots to "Tinker Shell: Ready". On the board the exception, EL0 and timer self-tests passed, every app printed its expected output (including "fp test passed"), and the shell commands for processes, threads, memory and objects all worked. The debug kernel reaches the shell in about 0.9 s and the release one in about 0.15 s. Nothing of the AArch64 port has run on a real Pi 3, and the other items below are untested on any board; QEMU models none of them. This is the list of what is left, roughly in the order things will go wrong; each item is explained in "Issues / TODO" (the bullet it names).

1. Console: works on a Pi 4 in the configuration above, so the divisor `early_uart_init` computes for a 3MHz clock was right for the clock the firmware left (this contradicts the "BSP: the AArch64 console" bullet's 48MHz assumption, which is not yet reconciled). Untested: a Pi 3 (its PL011 is wired to Bluetooth unless `dtoverlay=disable-bt` is set), and the Pi 4 without `enable_uart` or `disable-bt`
2. Boot: a Pi 4 boots through to the shell, including the timers (which need `CNTHCTL_EL2`/`CNTVOFF_EL2`). Which exception level the firmware started it at was not recorded. Untested: a start at EL1, a Pi 3, and `VPIDR_EL2`/`VMPIDR_EL2` left as found ("Arch: the AArch64 boot code")
3. Caches on: works on a Pi 4. `SCTLR_EL1` has the MMU, the data cache and the instruction cache on and both builds boot with every app, including `nx-test: shared page ok` (user code running a word it wrote, through the code written system call; `SCTLR_EL1.UCI` is clear, so on a Pi 4 this is the first run of that call and of EL0 with UCI off) and the loader's by-address cache maintenance for the code it writes; `CPUECTLR_EL1.SMPEN` is evidently set by the firmware there (the optional `BSP_CPUECTLR_EL1_SET` hook for a board that needs to set it is untested on hardware). Untested: a Pi 3, and the thread-exit app (`elfFpExitAArch64Test`, which needs an image of its own). the four-word `memset` has run on QEMU and the host only ("Arch: the AArch64 data cache")
4. Memory: only 32MB of RAM is mapped and used, 32 bit physical addresses (`TCR_EL1.IPS` 0, so a Pi 4's RAM above 4GB can't be mapped), a 2MB block split without break-before-make ("Arch: the AArch64 BSP maps 32MB", "Arch: the AArch64 MMU")
5. Pi 3 interrupts: the ARM local peripherals' routing of the GPU interrupt to core 0 is left at its reset value, and the UART's receive interrupt has only seen a typed character on QEMU's console ("Arch: the Pi 4's GIC-400", second half)
6. Pi 4 interrupts and timers: the GIC-400 interrupt and the generic timer tick, alarms and `CNTFRQ_EL0` work on a real Pi 4 (the timer self-test passed, ~21 ms for a 20 ms sleep and ~501 ms for 500 ms). Untested: the real GIC-400 with its security extensions and interrupt groups, the priority mask and end of interrupt, `CNTFRQ_EL0` as the firmware sets it, whether the BCM2835 system timer's interrupts (GIC 96 to 99, which QEMU never raises) should replace the generic timer ("Arch: the Pi 4's GIC-400")
7. FP/SIMD: the EL0 self-test and the `elfFp` app pass on a real Pi 4. Untested: the `FPCR`/`FPSR` bits beyond what QEMU implements, `CPTR_EL3` and trapped FP exceptions (class `0x2C`), which stop the process like any fault ("Arch: Floating point / SIMD")
8. Never taken even on QEMU: the FIQ and SError vectors and the AArch32 ones ("Arch: of the 16 AArch64 vectors")

The 32-bit ports' own real hardware caveats (the timer on a real Pi, cache on at startup) are under "Immediate".

# Issues / TODO

These are the things I need to address in a rough order:

## Immediate

* Caching on at startup causes BSP init failures - Device mappings shouldn't be cached
  * Done: device memory is now shared device memory (TEX 0, C 0, B 1) in `archArm/.../mmu/arm_mmu_memory.h`; it was normal non-cacheable memory (TEX 1), so the CPU could merge or reorder register accesses. RAM is unchanged. Only checked in QEMU, which ignores memory types; the caches are still off at startup, so turning them on is still untested
  * The AArch64 MMU code (`aarch64_mmu_memory.h`) has the same device memory attributes (Device-nGnRE); checked in QEMU and on a real Pi 4 (debug and release, data cache on)
* Timer not firing on a real Pi (it fires on `raspi1ap` and `raspi2b` in QEMU, ~100 ms after it is armed)
  * The compare is set ahead of the counter and re-checked (`bcm2835_timer_set_compare`), so a target that has already passed no longer waits for the counter to wrap; the host tests cover this against fake registers
  * Likely cause on hardware was the registers being mapped as normal memory (above); retest on a Pi
  * The system timer page is now mapped once by the BSP and shared by both timers and the clock, and a failed mapping is an assert instead of a driver using address 0 (the UART driver still ignores its mapping result)
* Kernel: The identity map of RAM is read/write/execute in every process, so the kernel can still run a user process's memory through its physical address
  * The kernel's own CODE part is declared read-only (no-execute) and only runs because the RWX RAM map is laid over it
  * Fix: map just what each process needs (kernel text read + execute, kernel data and heaps read/write, no execute) and drop the RWX RAM map in `kernel_initialise`; the kernel process's threads need the kernel text and data accessible at user level
  * Until then PXN on user-only code is the only barrier (ARMv7 only; the Pi 1 has no PXN)
  * AArch64: the kernel process's RAM can't be read-write-execute for EL0 (EL1 won't run a page EL0 can write), so `aarch64_map_user_ram` maps it read-write, never executable, except the kernel's code, which is read-execute. The narrower map per process is still open, and until then the kernel process's threads (at EL0, with RAM writable by them, which includes the page tables and the vector page's RAM) are as trusted as the kernel: nothing untrusted, such as a loaded application, may run in that process
* Memory permissions have only been tested with the caches off, in QEMU, which does not model the caches
  * No real Pi has run them, and QEMU's ARM1176 ignores XN, so Pi 1 execute-never is untested (the exec-from-heap boot check is Pi 2 only)
  * AArch64 (data cache on): the loader cleans the data cache and invalidates the instruction cache for the range it wrote (`tgt_code_loaded(start, size)`), and user code asks for the same with `tinker_code_written(start, size)` (`SYSCALL_CODE_WRITTEN`; `elfSharedPageTest` does, for the word it writes then runs). The 32-bit ports still have the caches off, where it is a no-op. A permission change needs a TLB invalidate for the megabyte or page
* Kernel: Object lifetime across processes - registry holds raw `process_t*` + object number, pipes/semaphores/shm/timers reference each other with no refcount or generation; recurring use-after-free class (shm delete, semaphore dangling, timer UAF)
  * Fix centrally: refcounted objects or generation-tagged handles so stale handles fail cleanly
  * Object ids wrap round once the 16-bit range is used up, so a stale id can name a newer object in the same process; generation tags would catch that too
  * Done: registry waiters - a thread blocked in `registry_wait_for` records the registry and name it waits on, and `obj_exit_thread` (thread exit, fault abort, process exit) removes it from the queue via `registry_thread_exit` before the thread is freed. A re-wait drops the old registration, a refused state change unwinds, and registry waiters have a non-NULL `waiting_on` (the thread itself). Covered by `test_registry_wait` (host only)
  * Open: the registry waiting map is bounded only by live threads - many threads each waiting on a distinct unregistered name can fill it and make other pipe opens fail with out-of-memory; a per-process thread or waiter limit would cap it
* Kernel: Heap allocation on IPC hot paths - unbounded latency and OOM inside the kernel (unchecked)
  * Done: the scheduler no longer allocates (per-priority ready queues are linked through `thread_t`, with a bitmap of non-empty priorities) and alarms are a fixed array in `alarm_manager_t`
  * Done: pipes - a pipe's readers and senders are fixed arrays of `MAX_PIPE_PEERS` (16), so `obj_pipe_send_message` (including the `PIPE_INTC` path from interrupt context) no longer allocates or builds an iterator; a link that doesn't fit is refused with `PIPE_TOO_MANY_PEERS`, leaving both pipes as they were
  * Done: semaphores - waiters are an intrusive FIFO linked through the thread (`thread_wait_link_t`), holders are an array of `MAX_SEMAPHORE_COUNT` (32) allocated once with the semaphore (the initial count may not exceed it), and a thread's held list is an array of `MAX_HELD_SEMAPHORES` (16). Taking, blocking, giving back, hand-over and exit allocate nothing; a thread already at its limit is refused with `SEMAPHORE_TOO_MANY_HELD` before it takes or queues, so a count handed to a waiter always has room
  * Open: the registry waiting map and the remaining list/queue users (see the collections below) still allocate
  * The collections (list, queue, stack, hashed_map) are heap-only; they have no pre-allocation option
  * Threads are dequeued from the scheduler before they are freed (asserted in `thread_exit`). If a thread could ever outlive its scheduler links, the fallback is a kernel-owned `sched_node_t` array indexed by thread slot; it isn't built
* Arch: Floating point / SIMD is implemented for the Pi 1, Pi 2 and (QEMU only, see below) Pi 3 and 4 (lazy per-thread switching with `fp_owner`, zeroed on every ownership change, FP block beside `tgt_context_t`; the kernel stays soft-float and `scripts/check-kernel-soft-float.sh` checks it - see "Floating point"). What is left:
  * AArch64: the EL0 self-test and the AArch64 `elfFp*` apps exercise FP/SIMD, on QEMU and (the EL0 self-test, `elfFpAArch64Test` and the `fp-trap-test` apps) on a real Pi 4, with switches at system calls and at a timer tick wherever it falls (the timer self-test and `elfFpAArch64Test`); an FP exception from the hardware (class `0x2C`) stops the process as a fatal program error, and the `aarch64_fpu_*` code only checks `FPCR`/`FPSR` bits that QEMU implements
  * Hard-float ABI is only used by the Pi 2 newlib example (multilib newlib, needs the rebuilt and republished toolchain image); the `elfFp*Test` apps stay `softfp`, the Pi 1 has no hard-float libtinker, and the kernel stays soft-float
  * Real hardware is untested (QEMU only): including `NSACR`/secure-world access to CP10/CP11 on a Pi 2, and the `FPEXC.EX`/`FP2V` (`FPINST`/`FPINST2`) path, which QEMU never exercises (the instruction order that keeps a pending exception from panicking the kernel is only checked in the disassembly)
  * Pi 2 multicore: one `fp_owner` isn't enough
  * The trap doesn't decode the instruction, so a real undefined instruction in user code costs one extra trap before it aborts

## Smaller follow-ups

* Arch: Reset and reserved exceptions taken in a privileged mode don't panic - only aborts (`bsp_abort`) and undefined instructions check the mode, so a kernel fault of those kinds is treated like a user one
* Arch: Every exception mode (FIQ, IRQ, undefined, abort, SVC) uses the same stack (`__ivtse` in `boot.S`/`boot2.S`), so an exception taken while another mode is still on that stack overwrites it. FIQ is masked at boot and the BSPs assert it stays masked, because the kernel isn't re-entrant from FIQ (the pipe and semaphore code assumes only IRQ and syscalls reach it); using FIQ would need that assumption revisited. The FIQ stub in `arm_vec.c` also saves the FIQ-banked r8-r12 rather than the interrupted mode's registers and goes through the IRQ path, so it needs reworking before any FIQ source is enabled
* Arch: the AArch64 MMU is checked on QEMU, which does not model the caches, and on a real Pi 4 (the EL0 self-test's and the Nx apps' permission faults, data cache on). The permissions (AP, UXN, PXN) are host-tested as bits and the EL0 self-test checks on QEMU that user mode can't read kernel memory, write a read-only page, run a data page or read the vector page, but QEMU isn't hardware. Splitting a 2MB block (`aarch64_unmap_memory` of part of one) replaces the block with a table of pages with no break-before-make, which the architecture allows to raise a TLB conflict abort on real hardware. There are no ASIDs (every mapping is `nG` and the TLBs are flushed whenever `TTBR0_EL1` changes), `TCR_EL1` has 32 bit physical addresses (so the Pi 4's RAM above 4GB can't be mapped), and `MAIR_EL1`'s normal attribute is write-back (RAM is cached). `aarch64_print_page_table` isn't written (nothing calls it yet)
* Arch: the AArch64 data cache is on, with the MMU, from `aarch64_enable_mmu`. It has run on a real Pi 4 (debug and release, every AArch64 app but the thread-exit one, `nx-test: shared page ok` included) and on QEMU, which does not model it. The Pi 3 shares the code and has never run on hardware at all. RAM is Normal write-back inner shareable, the UART, GIC and other registers are Device-nGnRE (`kernel_device_map_memory`), every RAM mapping has the same attributes (so a shared page is never mapped with two memory types) and there is no DMA, so the only maintenance is the set/way clean and invalidate before the cache is first used and the by-address clean and invalidate for code written at run time (the loader, and user code through `SYSCALL_CODE_WRITTEN` / `tinker_code_written(start, size)`, which checks that the whole range is readable memory in one of the caller's own mappings, non-empty and at most `TINKER_CODE_WRITTEN_MAX_SIZE` (1MB: a syscall isn't pre-empted), and calls `tgt_code_loaded`; `SCTLR_EL1.UCI` is clear, so an EL0 `dc`/`ic` is a fault (no app tries one, so that is the architecture's word, not checked), and no thread can flush lines of memory it shares with another process, which UCI allowed (evicting them by filling the cache still can be done); the 32-bit ports do the checks and the call is a no-op there. The host unit test checks the refusals (empty, past the mapping, over the limit, wrapping, unmapped); the range is checked for read access only, so the call also works on read-only code, like the `ic ivau` it replaces). `-mstrict-align` stays on, and is not an open point: the kernel reads and writes device registers from C, and an unaligned access to device memory faults whether the MMU is on or off, while the flag covers the whole image (the kernel's RAM, being normal memory, could take unaligned accesses, but the compiler can't tell the two apart). Open points: `CPUECTLR_EL1.SMPEN` (bit 6; needed for the caches to take part in coherency on the Cortex-A53 and A72, and by their manuals before any cache or TLB maintenance, so before the set/way clean) is assumed to be set by the firmware, as it evidently is on the Pi 4, and the kernel never reads it. A board that needs it set (or other `CPUECTLR_EL1` bits) can give the assembler the symbol `BSP_CPUECTLR_EL1_SET`, the bits to OR in (`assembler.args "-Wa,--defsym,BSP_CPUECTLR_EL1_SET=0x40"` on its component in `bspRaspberryPi/build.gradle`; `boot_aarch64.S` isn't run through the C preprocessor, so it is a `.ifdef` and not a `-D`): `kernel_start` then does the write first, at the level it was entered at, before the drop to EL1 and the clean. The catch is that `CPUECTLR_EL1` is only accessible below EL3 if the level above allows it (`ACTLR_EL3.CPUECTLR` for EL2 and EL1, `ACTLR_EL2.CPUECTLR` for EL1), and an access that isn't allowed traps to a level the kernel doesn't control. On the Pi the firmware's EL3 code starts the kernel at EL2, so the hook works only if that code set `ACTLR_EL3.CPUECTLR` (the kernel can't, it never runs at EL3 there), and if not the write traps and the board most likely hangs with nothing printed; that is why nothing is set by default and the Pi 4 is unchanged. For the same reason there is no warning when the bit is clear: reading it from the kernel at EL1 can trap in the same way, so it is not checked. The hook is only tested on QEMU (raspi4b built with `0x40`, started at EL3 where the write is allowed and QEMU ignores it: it boots to the shell); on hardware it is untested; `memset` (the 31MB clear in `kernel_initialise` took 27 s with byte stores and the caches off, 2.5 s with 64 bit stores and the instruction cache on) stores four words per pass of its main loop, checked in the disassembly only (the release loop is two `stp` and four loop instructions per 32 bytes where it was six instructions per 8, the debug one about half the instructions) and not timed on a board; `memcpy` is unchanged, as nothing at boot copies enough for it to show (the loader copies each app's segments, a few KB), and there is no `dc zva` block clear: the kernel proper can't use it (no asm, and it faults on device memory), so it would need an arch hook for the one clear that is known to be normal RAM, which would save the line reads of a write-allocate cache on a clear that is a small part of a boot of 0.15 s (release), and nothing shows that yet; and the walks are only coherent with the CPU's writes once the data cache is on, so test the last commit of the data cache change, not the one that made the walks cacheable
* Arch: the AArch64 BSP maps 32MB of RAM and nothing else but the UART page at boot: `kernel_initialise` also hard-codes a 32MB RAM mapping, the memory past 32MB isn't used, and the interrupt controller and timer pages of the Pi 3 and the GIC pages of the Pi 4 are mapped by `kernel_device_map_memory` (at virtual addresses it picks from `0x80000000` up, so on the Pi 4 they don't collide with the real `0xFE000000` and `0xFF800000` addresses; only the boot table identity maps the Pi 4's UART page, and it goes). The Pi 4's real peripheral addresses are in the `0x80000000`-`0xFFFFFFFF` range that `KERNEL_ADDRESS_SPACE`, `USER_ADDRESS_SPACE` and the `process_allocate_vmem` addresses use, so a process that is given that much virtual memory (nothing is, with 32MB of RAM) could be handed one. `-mstrict-align` is still on, and stays (see "Arch: the AArch64 data cache")
* Arch: of the 16 AArch64 vectors the tests only raise the sync one for the current level on SPx (the self-test); a throwaway build also took the SP0 and lower level AArch64 sync vectors (which panic as intended) and checked that every register comes back from a handler, and the Pi 3 timer self-test takes the lower level AArch64 IRQ vector (the current level one is handled the same, but the kernel never has IRQs unmasked, so it can't be reached), but the FIQ and SError vectors and the AArch32 ones have never been taken (the stubs are the same for all 16). The stub doesn't have the speculation barrier after `eret` that Linux adds, and every exception uses `SP_EL1`, which is the one 8KB boot stack (a debug build was at most 2.1KB deep on QEMU), so a stack overflow in the kernel is reported through the same stack. The report of every exception prints the frame address and the interrupted `pc`, `lr` and `pstate` (fine on a bring-up console, not something to leave on once there are user processes), including a user process's fault that the kernel handles. `ESR_EL1` and `FAR_EL1` are read first thing in C, which is only safe while every exception is masked, as they are while the kernel handles one (a kernel that unmasked would have to capture them in the stub); `FAR_EL1` is printed for every abort though it is unknown for some external aborts (`ESR_EL1.FnV`), and is not printed for a PC alignment fault, where it is valid. A bad stack pointer in the kernel makes the stub fault again in the same vector with no output (the boot stack at `0x80000` has nothing below it)
* Arch: the AArch64 boot code has run on QEMU, where the cores start at EL3, and on a real Pi 4 (to the shell; the level the firmware started it at was not recorded, so the EL2 drop and a start at EL1 are each untested until it is). Untested: a real Pi 3 and the secondary cores being parked by the firmware. The EL2 drop sets only `HCR_EL2`, `CPTR_EL2`, `CNTHCTL_EL2`, `CNTVOFF_EL2` and `SPSR_EL2`: `VPIDR_EL2` and `VMPIDR_EL2` keep whatever the firmware left, which matters if `MPIDR_EL1` is used (`tgt_initialise` writes `CPACR_EL1` itself, to trap FP/SIMD). A kernel that starts at EL1 gets no `CNTHCTL_EL2` or `CNTVOFF_EL2` from it, which the Pi 4's generic timers and clock need
* Arch: the Pi 4's GIC-400 and generic timers are checked on QEMU (`raspi4b`), which models the GIC without the security extensions, and work on a real Pi 4: the tick, the alarms, the timer self-test (a 20 ms sleep measured 20.0 ms) and the UART receive interrupt (the shell commands) all ran there, so the real GIC-400 and `CNTFRQ_EL0` are covered. Untested: the GIC with other firmware settings (interrupts left in group 0, or the kernel at a non-secure level that sees only group 1), and the BCM2835 system timer's interrupts (GIC shared interrupts 96 to 99), which QEMU never raises. The Pi 3's interrupts, tick and alarms are only checked on QEMU (`raspi3b`): the ARM local peripherals' routing of the GPU interrupt to core 0 is left at its reset value, the UART's receive interrupt only with a character typed on QEMU's console, and none of it on a real board. So the Pi 4's GIC-400, generic timers and routing have run on a real Pi 4, and nothing of the Pi 3's interrupt path (the BCM2835 controller, the routing) has run on a real Pi 3: resolving it means running it on that board. The Pi 4 uses the generic timer only because QEMU's `raspi4b` never routes the system timer's interrupts to the GIC (they do on a real Pi 4), so decision 7's choice of timer for the Pi 4 is to be revisited once that can be tested on hardware. The kernel's unit tests (`UNIT_TESTS`) are host-only; a throwaway build that ran them on QEMU (with a 64KB boot stack and FP save/load as no-ops) passed all but `test_syscall`, which builds its context in the host driver's layout
* Kernel: on 32-bit ARM the thread bootstrap passes the entry, the exit function and the stack pointer in `r0`-`r2`, while `tgt_set_context_param` writes `r5` and `r6` for a timer thread's callback parameters, so those don't appear to reach the callback (seen reading the AArch64 port; not changed or checked)
* Kernel: the interrupt manager runs the scheduler after every external interrupt (`int_handle_external_vector`), and the scheduler tick callbacks of `bsp_pi.c` and `bsp_pi2.c` (`bsp_scheduler_timeout`) switch threads too, so a tick switches twice. With two threads of the same priority and no other ready thread that switches straight back (found on the AArch64 Pi 3 port, whose tick callback therefore does nothing: its timer self-test failed with the double switch); with three the tick skips a thread. The 32-bit ports are unchanged and the double switch is unchecked there
* Driver: `bcm2835_uart_getc` (called from the UART interrupt handler) polls the receive FIFO with no retry limit, so an interrupt taken with the FIFO empty would hang the kernel in the handler. The AArch64 interrupt paths (the Pi 3's since stage 8, the Pi 4's since stage 8b) reach it. It is shared with the 32-bit ports, so a fix (check the FIFO once, or bound the retries) changes their behaviour and needs the user's sign-off (a hardware polling loop without a retry limit); to sort later
* Arch: on AArch64 an IRQ taken at the current EL (`SPx`) is treated as a thread's (`bsp_aarch64_is_irq` in `bsp_aarch64.c`), so the dispatcher could switch away from EL1 code. The kernel never unmasks IRQ at EL1, so it can't happen today and the hardening (making it a kernel panic; the syscall path needs `SPx` for the boot code, the IRQ path doesn't) can't be tested while that holds
* Arch: FIQ is never wanted on AArch64: it is masked in every thread frame and on exception entry, the handler asserts it, no interrupt source is routed to it (the GIC and the BCM2835 controller are set up for IRQ only), and the FIQ vectors share the generic stubs that report and panic (never taken, see the vectors item above). Using FIQ would need the same rework as the 32-bit item above (the kernel isn't re-entrant from FIQ, and every exception uses the one `SP_EL1` stack), plus a GIC group 0 and signalling setup
* Driver: the ARM generic timer driver (`driverTimerArmGeneric`) reads and writes the timer registers with AArch64 `mrs`/`msr`, which is the only AArch64-specific part. A 32-bit board with it (Cortex-A7, CP15 `c14`) would need ARMv7 accessors; none are written as no 32-bit board needs them
* BSP: the AArch64 console works on a real Pi 4 with `enable_uart=1` and `dtoverlay=disable-bt` at 115200 baud (the 3MHz divisor was right there, so the 48MHz assumption that was here before was wrong for that configuration), but the clock is not read or set by the code, so it depends on the firmware's `config.txt`. Untested: a Pi 3, where the Pi 3 wires the PL011 to Bluetooth unless `dtoverlay=disable-bt` is set (the GPIO 14/15 console is the mini UART otherwise), and the Pi 4 pull-up registers are not the BCM2835 `GPPUD` ones. QEMU ignores all of these
* BSP: the AArch64 boot stack is a fixed 8KB (`__BOOT_STACK_SIZE` in `linker64.ld`) straight after the boot code with no guard, so an overflow corrupts it. It is the kernel's only stack: `kernel_main` and the boot, and every exception, run on it, so the kernel unit tests, which need more than 8KB, would need it enlarged to run on the target. `linker64.ld` page aligns every section like the 32-bit script, which pads the raw image with about 23KB of zeros in a release build, and the boot page table's 64KB pool is in bss, so it is in the raw image too
* BSP: `bcm2835_uart_putc` and `bcm2835_uart_getc` poll the UART without a retry limit (pre-existing; the CLAUDE.md rule asks for one, and a wedged UART hangs the panic path). `delay` in the same file lists its counter as an input although `subs` changes it (it works at `-O0` under the pragma), and `bcm2835_uart_get_device` doesn't check `kernel_device_malloc`
* Kernel: `mem_init_memory_pool` ignores the result of `create_mspace_with_base` and always returns true, so a pool too small for its header is used anyway
* Kernel: Syscalls cast priorities to 8 bits (`priority_t`) before the ceiling check, so an out-of-range value silently becomes a different priority instead of `PARAMETERS_OUT_OF_RANGE`
* Kernel: The unwind paths added for allocation failures (`process_create`, `thread_create`, `arm_map_memory`) are mostly untested; only a few host tests force a failure
* BSP: `bsp_pi.c` and `bsp_pi2.c` are largely duplicated - share the common parts
* Loader: `loader_segment_overlaps` compares every `PT_LOAD` header with every other, reading each from the ELF, and the header count is only bounded by the file size - cap it (e.g. `LOADER_MAX_SEGMENTS`) before the loop if an untrusted ELF can reach `load_elf`
* Loader: a zero-size `PT_LOAD` segment still produces a zero-size part - check `mem_sec_create` and the MMU accept it, or skip it
* Loader: `loader_page_flags` ends its loop on an `(unsigned)-1` sentinel from `el_findphdr` rather than a count
* Arch: `arm_map_memory` doesn't reject a range that runs past 4GB, so the 32-bit address casts wrap onto low addresses (the rollback wraps the same way)
* Arch: `arm_map_page` overwrites an existing 4K entry without checking it, while `arm_map_section` refuses to replace a mapped megabyte, so the rollback of a failed `arm_map_memory` zeroes pages it overwrote, and any identical mapping that was already there, instead of restoring them (no caller maps over live pages today)
* Arch: A section that replaces an empty coarse table leaves the table in the pool (one per megabyte at most), and an empty coarse table still marked PXN counts as a kernel-executable conflict (only if its pages were cleared outside `arm_unmap_range`)
* Arch: `NO_PRIVILEGE` with a read-only access gives a reserved AP encoding (pre-existing)
* Arch: The long statics in `arm_mmu.c` that predate the memory permissions work (`arm_split_section`, `arm_get_lvl2_table`, `arm_map_section`, `arm_map_page`) have no prototype at the top of the file
* Kernel: `kernel_initialise` can't check that unmapping the first kernel RAM map worked (`tgt_unmap_memory` returns `void`), so a failure shows as the "Kernel RAM not mapped" assert on the map after it; `load_processes` walks the app table until a zero offset with no upper bound
* Kernel: `loader_range_t` has no create/initialise function and `loader_free_parts` sits at the bottom of `loader.c` though it is short enough for the top
* Tests: `loader_page_flags` and `loader_add_parts` are static and never run on the host, and `loader_split_segment` has no test for an unshared head with a shared tail on a two page segment or for a segment ending exactly on a page boundary beside a neighbour
* utilBuilder: App names are written as US-ASCII, so a non-ASCII name becomes `?`; duplicate names aren't detected; a Windows style path on Linux isn't reduced to its file name; `PayloadTest` takes `ENTRY_SIZE` from `Payload` so a wrong constant isn't caught (hard-code 36), and it doesn't check the name padding is all zero or a non-ASCII name
* CI: The boot checks match the abort line and the `Fatal Fault: process: <app>` line separately, so another process's permission abort satisfies the first; matching the pair across lines would tie them together
* Apps: `elfNxTest/linker.ld` has no rule for `.ARM.exidx`/`.eh_frame` (orphans if a release build emits them), `elfLoaderTest/linker.ld` only matches `*(.data.*)` so a plain `.data` would be an orphan, and the `elfNxTest` apps are only built for `tinkerArm6` (and AArch64)
* Apps: CI (`build.yml`) and `scripts/local-verify.sh` build the 32-bit apps in debug only. The `elfFp*Test` apps used to fail every release build with `-Werror=inline` in `fp_test_common.h`; it now ignores `-Winline` and they build in release on both architectures, and `scripts/boot-aarch64-kernels.sh` boots the AArch64 release apps, but the 32-bit release apps aren't built by CI yet
* AArch64 apps: the published toolchain image has to be rebuilt and republished once (the `Dockerfile` installs the AArch64 runtime now; the rebuild is triggered by the merge of the change to `Dockerfile`/`docker/`, and the Dockerfile's aarch64-elf stage itself has only been tried as a simulation of its `installTinkerAArch64` step, not as a full image build). Until then CI's `scripts/build-aarch64-apps.sh` installs the runtime into the image's toolchain itself, which works with the old and the new image
* AArch64 apps: only QEMU, which does not model the caches. The loader cleans the data cache and invalidates the instruction cache for the code it writes before the app runs (`tgt_code_loaded`), and `elfSharedPageTest` does the same for the word it writes itself; none of that can be seen on QEMU
* libtinker: `_write` passes a `size_t` length to `tinker_debug` as an `int` and still returns the full length, and `_sbrk` passes its `ptrdiff_t` increment to `tinker_sbrk` as an `int32_t`, so a write or a break change over 2GB is truncated on AArch64 (the casts are no-ops on the 32-bit ports, where this was always so); nothing asks for that much, and a guard would change the 32-bit stubs too, so it is left for a decision

## Longer term

* Multicore not supported; hence why works on Pi1 but not Pi2 
* Kernel: Nothing is preemptible at present - syscalls and interrupts run to completion. This will be fixed when multicore support is added
* Kernel: `virtual_to_real` in `interrupt_manager.c` is marked TODO ("the below code needs fixing") - it mixes kernel and user address ranges and needs a rewrite before fault paths are trusted
* Stdio for Pi is reading one char a time, should read all available data
* Kernel: Review TODO/FIXMEs and add them here
* Kernel: Add DMA support for pipes
* Kernel: Timeouts on pipe (open/read/write)
* Kernel: User pointer validation is opt-in per syscall handler (`user_ptr`/`user_str`) - one missed call is a hole; validate centrally from a per-syscall argument description
* Kernel: Privilege is binary (kernel vs user) - drivers needing `mmap` must be the kernel process, at odds with user-space drivers
* Arch: `archAArch64` shares nothing with `archArm`: the exception vectors, the ESR decode, the MMU, the thread contexts, the syscall path, user mode and FP/SIMD switching are real. The BCM2835 interrupt controller and timer work on the Pi 3 (stage 8), and the GIC-400 and generic timers on the Pi 4 (stage 8b; `driverIntcGic400`, `driverTimerArmGeneric`), and the caches are on (stage 11). The core is 64-bit clean (stage 2: syscall parameters, memory parts, sizes and counts are `mem_t`, addresses print with `%p`/`%P`), and the MMU is real (stage 5: `aarch64_mmu.c`), but the virtual address layout is still the 32-bit one: `KERNEL_ADDRESS_SPACE`, `USER_ADDRESS_SPACE` and `MAX_VIRTUAL_ADDRESS` in `config.h` stay as they are, as AArch64 processes use the lower 4GB of the 512GB that `TTBR0_EL1` translates
* Kernel: `tinker_time_t` holds `int32_t` seconds, so the system time wraps after 68 years of uptime on every target; the app table `utilBuilder` writes has 32-bit words on every target, so `kernel_initialise` reads it with `uint32_t`, not `mem_t`
* Toolchain: Upgrade newlib from 2.5.0 (2016) - Tinker no longer patches newlib, so it is mostly a version, URL and SHA-512 change in `newlib/build.gradle`
  * Extend `elfNewlibTest` first so it covers more than printf/malloc (stdio, `exit`/`abort`, time, `errno`), otherwise a libc regression goes unnoticed
  * Drop the `-w -Wno-implicit-*` `CFLAGS_FOR_TARGET` hacks if the new release builds cleanly with gcc 16
  * `crt0` should call `__libc_init_array` (static constructors); newer newlib may also want more stubs (`getentropy`, `_init`/`_fini`)
  * Check the `--disable-libgloss` / `--disable-newlib-supplied-syscalls` flags still apply, and `struct _reent`/`errno` handling (newer newlib can make them thread-local or smaller)
* Doc: Doc it with doxygen
* CI: Claude review agents on PRs (security, simplicity, size, code guidelines)
  * Agents in `.claude/agents/` so they work locally in Claude Code as well as in CI
  * One workflow (Claude Code GitHub Action) runs them in parallel on the PR diff and posts a single combined review with inline comments
  * Size agent is given real `arm-eabi-size` numbers for the base and PR release kernels
  * Guidelines agent covers the CLAUDE.md rules the compiler can't; enforce the rest with flags (e.g. `-Wvla`, `-Wstack-usage`)
  * Advisory only, never a required check; run on request (`review` label or `@claude review` comment), not on every push
  * Treat PR content as untrusted: `pull_request` (not `pull_request_target`), read-only code access plus commenting, only for my PRs/comments
  * Needs an Anthropic API key or Claude subscription token as a repo secret

# Debugging

Starting QEMU for the Raspberry Pi build. These boot the kernel ELF without any user processes; to include processes boot a packaged image with `-bios kernel.img` instead of `-kernel ...` (see Packaging Builds), and debug it with the same kernel ELF in gdb.

    # Start the emulator, local console (stdio)
    qemu-system-arm -kernel bspRaspberryPi/build/exe/armRaspPi2/debug/armRaspPi2 -gdb tcp::1234 -no-reboot -no-shutdown -machine raspi2b -serial stdio -display none

    # Start the emulator - wait for debugger to attach, print out to netcat on port 12345
    qemu-system-arm -m 1024M -kernel bspRaspberryPi/build/exe/armRaspPi2/debug/armRaspPi2 -gdb tcp::1234 -no-reboot -no-shutdown -machine raspi2b -serial tcp:127.0.0.1:12345 -S
	
or

    qemu-system-arm -kernel bspRaspberryPi/build/exe/armRaspPi2/debug/armRaspPi2 -gdb tcp::1234 -no-reboot -no-shutdown -machine raspi2b -serial stdio -display none

    # Start a debugger
    arm-eabi-gdb bspRaspberryPi/build/exe/armRaspPi2/debug/armRaspPi2
    # Connect to the debugger
    target remote localhost:1234
    # Set a breakpoint at the start
    b kernel_main
    # Start the kernel
    continue

The AArch64 kernels are started with `qemu-system-aarch64` from a packaged image, not the bare ELF: the kernel reads the application table that follows its text, which an ELF doesn't have (see "Packaging Builds"). Debug it with `aarch64-elf-gdb` on the same ELF:

    qemu-system-aarch64 -kernel kernel8.img -gdb tcp::1234 -S -no-reboot -no-shutdown -machine raspi4b -serial stdio -display none
    aarch64-elf-gdb bspRaspberryPi/build/exe/armRaspPi4/debug/armRaspPi4
    (gdb) target remote localhost:1234
    (gdb) b kernel_main
    (gdb) continue

`-machine raspi3b` and the `armRaspPi3` ELF are the Pi 3.
	
# Concepts
Below is a description of the core concepts of the kernel and the rational of any design decisions.
## Locking
Locking is absent as it's a single-core kernel and pre-emption in syscalls/interrupts is disabled. In the future this will change but for now it keeps it simple and small.
## Process & Threads
Proceses are used as the container that stores everything related to the process - threads, objects and memory etc. As we're aiming for real-time, when a process creates a new process, any memory for the new process is allocated from the parent process. The exclusion for this is the processes initialised from the kmain() code where the process's memory is taken from the main pool. This avoids problems with possible starvation. Later on, with an ELF loader, it's possible that any new process could also be loaded from the main pool.
## Pipes (messaging inc. interrupts)
Pipes are used to send messages between processes and can register as interrupt handlers. They can be created as senders, receivers or both. Their width (message size) and depth (message count) are predefined. When multipled together, and aligned, it equals the amount of memory requred.

A pipe keeps its peers (the readers it sends to, the senders that send to it) in fixed arrays of `MAX_PIPE_PEERS` (16) in the order they were linked, so sending never allocates. Opening a pipe that would take any pipe over that limit fails with `PIPE_TOO_MANY_PEERS` and changes nothing. As the peers are capped, one hostile process can open a public named pipe that many times and every later legitimate open fails with `PIPE_TOO_MANY_PEERS` until it closes them or exits. That includes the kernel's interrupt and device pipes, so it's bounded by the registry access level of the pipe. Before the cap the same abuse could instead drain the owner's memory pool. If it matters, the fix is a per-process cap on the slots a process holds on another process's pipe.

Once a message has been read by the application, it must be acknowledged. This is because the read gets a pointer to the buffer and the acknowledment frees that memory so another can write into it.

There's a built in Pipe in the kernel called 'in' which can be used to read characters from the character input device (like a UART or keyboard). Its access is chosen by the BSP (`UART_INPUT_ACCESS`), see the registry below.
## Semaphores
Support priority inheritance. Waiters queue first come, first served through links in the thread, and a semaphore records who holds it in an array of `MAX_SEMAPHORE_COUNT` (32) in the order they took it: the initial count can't exceed that, and priority inheritance boosts the first holder. A thread holds at most `MAX_HELD_SEMAPHORES` (16) counts; taking or waiting for one more fails with `SEMAPHORE_TOO_MANY_HELD`, as the room is checked when the thread blocks so being handed a count can't fail.

A thread waits on one thing at a time (a semaphore, a registry name or a sleep), and the wake-up paths rely on it: for example the sleep alarm doesn't dequeue the thread from a semaphore. Any new blocking call must refuse a thread that is already waiting.
## Shared Memory
Nothing special here.
## Timers
Nothing special here.
## Objects (the registry)
The register stores objects by name so they can be looked up by different processes.

Pipes, semaphores and shared memory choose who may open them when they are created, using a `tinker_object_access_t`:

| Access | Who can open it |
| --- | --- |
| `OBJECT_ACCESS_PRIVATE` | the creating process only |
| `OBJECT_ACCESS_FAMILY` | the creating process and every process it started, directly or indirectly |
| `OBJECT_ACCESS_PUBLIC` | any process |

`OBJECT_ACCESS_UNKNOWN` is rejected with `PARAMETERS_INVALID`. Kernel processes can open anything. An open the access level refuses returns `PERMISSION_DENIED` straight away and never waits for the name, so opening a pipe that doesn't exist yet is still the only open that blocks. A process's family is its chain of creators; once a creator exits the chain is cut there, so its descendants are no longer in its family.

The BSP decides who can read the console: it creates the UART input pipe as `OBJECT_ACCESS_PRIVATE`, owned by the kernel, so only kernel processes (the kernel shell) can open it.
## Drivers
Drivers are written as userland services with MMIO through the MMU.

The kernel Board Support Package (BSP) should only have drivers for timers and a debugging port such as a UART.

The root Interrupt Handler should be part of the kernel, other ones should really be installed as
user processes/servers that listen to the pipe.

# Third Party Software

A list of third party software under their associated licenses.

## ISC License

* libelf, https://github.com/gdboot/elfload

Used to parse ELF files when loading them as new processes

## Public Domain

* dlmalloc, http://g.oswego.edu/dl/html/malloc.html

Use of mspaces as the underlying memory pool implementations
