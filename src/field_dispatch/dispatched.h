// The functions the x86_64 assembly (build/fr.asm, build/fq.asm) exports,
// without the Fr_/Fq_ prefix: each is dispatched between the assembly and the
// portable code by field_dispatch.h.
#define FIELD_DISPATCHED(X) \
    X(copy) \
    X(copyn) \
    X(add) \
    X(sub) \
    X(neg) \
    X(mul) \
    X(square) \
    X(band) \
    X(bor) \
    X(bxor) \
    X(bnot) \
    X(shl) \
    X(shr) \
    X(eq) \
    X(neq) \
    X(lt) \
    X(gt) \
    X(leq) \
    X(geq) \
    X(land) \
    X(lor) \
    X(lnot) \
    X(toNormal) \
    X(toLongNormal) \
    X(toMontgomery) \
    X(toInt) \
    X(isTrue) \
    X(rawCopy) \
    X(rawZero) \
    X(rawSwap) \
    X(rawAdd) \
    X(rawSub) \
    X(rawNeg) \
    X(rawMMul) \
    X(rawMMul1) \
    X(rawMSquare) \
    X(rawToMontgomery) \
    X(rawFromMontgomery) \
    X(rawIsEq) \
    X(rawIsZero) \
    X(rawShr) \
    X(rawShl) \

