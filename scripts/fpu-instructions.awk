# Reads "objdump -d" output of an ARM ELF and reports which instructions use the FPU, for the check-*-float.sh scripts.
# An FPU instruction is a VFP/NEON mnemonic (v...) or an mrc/mcr/mrrc/mcrr/ldc/stc/cdp family access to coprocessor 10/11.
# Instruction lines are split on tabs, which also covers the two halfword Thumb-2 encodings ("f240 8116"):
#   "    8000:<tab>ee105fb0 <tab>mrc<tab>15, 0, r5, cr0, cr0, {5}"
# With -v exempt='<regex>' instructions inside symbols matching it are counted as EXEMPT instead of reported.
# Output lines: "INSTRUCTIONS <n>", "EXEMPT <n>" and one "FPU <symbol>: <instruction line>" per non-exempt FPU instruction.
BEGIN {
    FS = "\t"
    instructions = 0
    exempt_count = 0
}

/^[0-9a-f]+ <.*>:$/ {
    symbol = $0
    sub(/^[0-9a-f]+ </, "", symbol)
    sub(/>:$/, "", symbol)
    next
}

$1 ~ /^ *[0-9a-f]+:$/ && $2 ~ /^[0-9a-f]+( [0-9a-f]+)? *$/ {
    instructions++
    mnemonic = $3
    coprocessor_access = mnemonic ~ /^(mrc|mcr|mrrc|mcrr|ldc|stc|cdp)/ && $4 ~ /^p?1[01],/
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
}
