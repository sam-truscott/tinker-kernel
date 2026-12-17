# Reads "llvm-objdump -d" output of an ARM ELF and reports which instructions use the FPU, for the check-*-float.sh scripts.
# An FPU instruction is a VFP/NEON mnemonic (v...) or an mrc/mcr/mrrc/mcrr/ldc/stc/cdp family access to coprocessor 10/11.
# Instruction lines are split on tabs; the encoding is a word, two halfwords for a 32-bit Thumb-2 instruction or bytes
# for data:
#   "    8000: ee105fb0     <tab>mrc<tab>p15, #0x0, r5, c0, c0, #0x5"
# With -v exempt='<regex>' instructions inside symbols matching it are counted as EXEMPT instead of reported.
# Output lines: "INSTRUCTIONS <n>", "EXEMPT <n>", "UNKNOWN <n>" (what llvm-objdump could not decode) and one "FPU <symbol>: <instruction line>" per non-exempt FPU instruction.
BEGIN {
    FS = "\t"
    instructions = 0
    exempt_count = 0
    unknown_count = 0
}

/^[0-9a-f]+ <.*>:$/ {
    symbol = $0
    sub(/^[0-9a-f]+ </, "", symbol)
    sub(/>:$/, "", symbol)
    next
}

$1 ~ /^ *[0-9a-f]+: [0-9a-f]+( [0-9a-f]+)* *$/ {
    instructions++
    if ($2 == "<unknown>") {
        unknown_count++
    }
    mnemonic = $2
    coprocessor_access = mnemonic ~ /^(mrc|mcr|mrrc|mcrr|ldc|stc|cdp)/ && $3 ~ /^p?1[01],/
    if (mnemonic ~ /^v[a-z]/ || coprocessor_access) {
        if (exempt != "" && symbol ~ exempt) {
            exempt_count++
        } else {
            print "FPU " symbol ": " $0
        }
    }
}

END {
    print "INSTRUCTIONS " instructions
    print "EXEMPT " exempt_count
    print "UNKNOWN " unknown_count
}
