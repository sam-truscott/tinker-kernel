# Reads "llvm-objdump -d" output of an AArch64 ELF and reports which instructions use FP/SIMD, for the check-*-float.sh scripts.
# An FP/SIMD instruction is a mnemonic starting with f (fmov, fadd, fcvt, ...; no other AArch64 mnemonic does), or one
# with an operand naming a vector or FP register (v0-v31, q0-q31, d0-d31, s0-s31, h0-h31, b0-b31, ldp q0, q1 and so on)
# or FPCR/FPSR (llvm-objdump writes system registers in upper case). Symbol names (<...>) and comments (// ...) are not
# operands, and a register is one or two digits.
# Instruction lines are "   80034: d5033fdf     <tab>isb" or "   80004: d53800a0     <tab>mrs<tab>x0, MPIDR_EL1".
# With -v exempt='<regex>' instructions inside symbols matching it are counted as EXEMPT instead of reported.
# Output lines: "INSTRUCTIONS <n>", "EXEMPT <n>", "UNKNOWN <n>" (what llvm-objdump could not decode) and one "FPU <symbol>: <instruction line>" per non-exempt instruction.
BEGIN {
    FS = "\t"
    instructions = 0
    exempt_count = 0
    unknown_count = 0
}

/^Disassembly of section/ {
    symbol = ""
    next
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
    operands = tolower($3)
    sub(/ *\/\/.*$/, "", operands)
    gsub(/<[^>]*>/, "", operands)
    register_operand = 0
    token_count = split(operands, tokens, /[ ,{}\[\]!]+/)
    for (token = 1; token <= token_count; token++) {
        if (tokens[token] ~ /^([vqdshbzp]([0-9]|[0-9][0-9])(\..*)?|za[0-9]*(\..*)?|zt0|fpcr|fpsr)$/) {
            register_operand = 1
        }
    }
    if (mnemonic ~ /^f[a-z]/ || register_operand) {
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
