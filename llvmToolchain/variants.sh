# The runtime variants (sourced by install-compiler-rt.sh and newlib/install-newlib-llvm.sh), one per
# line: <directory under lib/clang-runtimes>|<target triple>|<compiler flags>|<what is built>|<extra
# compiler-rt CMake options>. multilib.yaml maps a program's flags to these directories, so keep the
# two in step.
#   armv6_soft        Pi 1 (ARM1176): the kernel and every app, soft-float (softfp apps use it too).
#                     compiler-rt's optimised soft-float assembly needs ARMv6T2, so it's the C version
#   armv7a_soft       Pi 2 kernel and its softfp apps
#   armv7a_hard_neon  Pi 2 apps with the hard-float ABI (VFPv4/NEON)
#   aarch64           Pi 3/Pi 4 apps that use FP/SIMD, and the newlib headers for every AArch64 build
#   aarch64_nofp      builtins for the Pi 3/Pi 4 kernel and the apps built -mgeneral-regs-only: no
#                     FP/SIMD register use (soft-float ABI, as -mgeneral-regs-only can't compile the
#                     floating point helpers; the same calls for integer code), no unaligned access
#                     (-mstrict-align, as the kernel) and no SME routines (they come with FMV)
tinker_variants=(
	'arm-none-eabi/armv6_soft|arm-none-eabi|-marm -mcpu=arm1176jzf-s -mfloat-abi=soft|builtins newlib|-DCOMPILER_RT_ARM_OPTIMIZED_FP=OFF'
	'arm-none-eabi/armv7a_soft|arm-none-eabi|-marm -march=armv7-a -mfloat-abi=soft|builtins newlib|'
	'arm-none-eabi/armv7a_hard_neon|arm-none-eabihf|-marm -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard|builtins newlib|'
	'aarch64-none-elf/aarch64|aarch64-none-elf|-march=armv8-a|builtins newlib|'
	'aarch64-none-elf/aarch64_nofp|aarch64-none-elf|-march=armv8-a+nofp+nosimd -mabi=aapcs-soft -mstrict-align|builtins|-DCOMPILER_RT_DISABLE_AARCH64_FMV=ON'
)
