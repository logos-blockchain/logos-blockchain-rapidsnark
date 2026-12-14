# Patch Notes: x86_64 Runtime CPU Dispatch for ADX/BMI2 Field Assembly

## Problem

When built with `USE_ASM=ON` on `x86_64` (the default on Linux and macOS x86_64), the ffiasm-generated assembly files `build/fr.asm` and `build/fq.asm` unconditionally execute Intel ADX (`adcx`, `adox`) and BMI2 (`mulx`) instructions without checking CPU feature support. On x86_64 CPUs lacking ADX and/or BMI2 (e.g., Intel Haswell / pre-Broadwell or AMD pre-Zen), any binary linking `libfr`/`libfq` dies with `SIGILL` — typically before `main()`, because global static constructors in `depends/ffiasm/c/alt_bn128.cpp` invoke the Montgomery field routines during library initialization.

An exhaustive audit of all mnemonics in `build/fr.asm` and `build/fq.asm` shows:
- Zero SSE/AVX/XMM instructions anywhere in either file.
- Zero BMI1 or other post-baseline x86_64 instructions besides `adcx`, `adox`, and `mulx`.
- Exactly 210 `adcx`/`adox` (`122 adcx` + `88 adox`) and 116 `mulx` instructions per field (326 total per field), confined strictly to four functions per field.

## Dispatched Functions (8 Total)

| Field | Function | `mulx` | `adcx` | `adox` |
|-------|----------|-------:|-------:|-------:|
| Fr | `Fr_rawMMul` | 36 | 39 | 28 |
| Fr | `Fr_rawMSquare` | 36 | 39 | 28 |
| Fr | `Fr_rawMMul1` | 24 | 24 | 16 |
| Fr | `Fr_rawFromMontgomery` | 20 | 20 | 16 |
| Fq | `Fq_rawMMul` | 36 | 39 | 28 |
| Fq | `Fq_rawMSquare` | 36 | 39 | 28 |
| Fq | `Fq_rawMMul1` | 24 | 24 | 16 |
| Fq | `Fq_rawFromMontgomery` | 20 | 20 | 16 |

All other functions in `build/fr.asm` and `build/fq.asm` use only baseline x86_64 integer instructions and remain untouched.

## Design

### 1. Lazy Function-Pointer Indirect Jump (No GNU IFUNC)

To work uniformly across Linux x86_64 ELF (PIC shared libraries, PIE executables, `-static -no-pie` static binaries, Android x86_64) and macOS x86_64 Mach-O (`nasm -fmacho64 --prefix _`):

- Each original ADX/BMI2 implementation label in `build/fr.asm` and `build/fq.asm` is renamed to `<Pfx>_raw*_adx`.
- The four global entry points (`<Pfx>_rawMMul`, `<Pfx>_rawMSquare`, `<Pfx>_rawMMul1`, `<Pfx>_rawFromMontgomery`) remain `global` and execute a single RIP-relative indirect tail-jump (`DEFAULT REL` is already active):
  ```nasm
  Fr_rawMMul:
          jmp     qword [Fr_rawMMul_ptr]
  ```
- Four non-global, 8-byte aligned (`align 8`) 64-bit pointers in `section .data` (`<Pfx>_raw*_ptr`) are statically initialized to lazy resolver stubs (`<Pfx>_raw*_resolve`).
  - Because `section .data` is writable, `dq <Pfx>_raw*_resolve` produces standard `R_X86_64_RELATIVE` (ELF PIC) / rebase (Mach-O) relocations with zero text relocations.
  - Because the `*_ptr` and `*_adx` / `*_generic_wrap` labels are file-local (non-global), RIP-relative `jmp`, `lea`, and `mov` require no GOT entries and work cleanly when static archives (`libfr.a`, `libfq.a`, `librapidsnark-fr-fq.a`) are linked into shared objects (`librapidsnark.so`).
  - External C calls from assembly (`<Pfx>_x86_64_use_adx_bmi2` and `<Pfx>_raw*_generic`) follow the existing `%ifdef PIC` / `WRT ..plt` convention already used for `<Pfx>_fail`.

### 2. Static-Initialization Order & Thread Safety

- No C++ dynamic constructor is required to initialize dispatch: on the very first call to any of the four functions (including from another translation unit's static initializer such as `alt_bn128.cpp`), the pointer points to `<Pfx>_raw*_resolve`, which calls `<Pfx>_dispatch_init`.
- `<Pfx>_dispatch_init` invokes `extern "C" int <Pfx>_x86_64_use_adx_bmi2()`, which uses a zero-initialized `.bss` state variable (`static int dispatch_state = 0`) and GCC/Clang atomic builtins (`__atomic_load_n`, `__atomic_compare_exchange_n`, `__atomic_store_n` with acquire/release ordering and `pause` backoff) to perform CPU detection and environment variable inspection **exactly once** with zero `pthread` / `std::call_once` linkage issues under `-static`.
- CPU detection checks:
  1. Environment variable `RAPIDSNARK_FORCE_GENERIC=1` (if set to `"1"`, forces the generic path even on ADX/BMI2 CPUs).
  2. `CPUID` leaf `0` (`EAX >= 7`), then `CPUID` leaf `7`, subleaf `0` (`EBX` bit 8 = BMI2 and bit 19 = ADX). Using direct `cpuid` avoids compiler-version gaps in `__builtin_cpu_supports("adx")` on older GCC/Clang and avoids extra `libgcc`/`compiler-rt` symbol dependencies while checking the exact same architectural bits.
- `<Pfx>_dispatch_init` writes all four 8-byte aligned pointer slots in `.data` with plain aligned 64-bit `mov` instructions. On x86_64, naturally aligned 64-bit loads (`jmp qword [ptr]`) and stores (`mov [ptr], rax`) are architecturally atomic (Intel SDM Vol. 3A §8.1.1). If two threads race on the first call, both serialize inside `use_adx_bmi2_once`, obtain the identical decision, and store the identical target addresses; concurrent readers observe either the initial resolver address or the final target address, never a torn pointer.
- After initialization, the ADX/BMI2 fast path adds only a single predicted indirect tail-jump per call.

### 3. Generic Fallback Without Symbol Clashes

- `src/fr_x86_64_dispatch.cpp` (compiled into `fr` and `rapidsnarkStaticFrFq`) and `src/fq_x86_64_dispatch.cpp` (compiled into `fq` and `rapidsnarkStaticFrFq`) include `../build/fr_raw_generic.cpp` and `../build/fq_raw_generic.cpp` inside an anonymous namespace (`namespace { namespace generic_impl { ... } }`) after pre-including `*_element.hpp`, `<cstring>`, and `<gmp.h>`.
- Because all 23 functions in `*_raw_generic.cpp` receive internal linkage, none of them can collide with the assembly symbols in `fr.asm`/`fq.asm` (12 of which share names with `*_raw_generic.cpp`), and unused functions are dead-code-eliminated by the compiler.
- Each dispatch `.cpp` exports only its own 5 `extern "C"` symbols (`<Pfx>_x86_64_use_adx_bmi2` and the four `<Pfx>_raw*_generic` wrappers, with `<Pfx>_rawMSquare_generic(r, a)` forwarding to `generic_impl::<Pfx>_rawMMul(r, a, a)` matching `*_generic.cpp`).
- `libfr` and `libfq` remain completely independent (neither depends on symbols from the other) and contain zero duplicate symbols when combined in `rapidsnarkStaticFrFq`.

### 4. Register & Stack-Alignment Audit of Assembly Call Sites

Auditing all four ADX implementations and all 28 internal call sites per field in `build/fr.asm` (and the 28 identical call sites in `build/fq.asm`) revealed two critical contracts beyond the System V AMD64 ABI:

1. **Preserved caller-saved registers**:
   - The original ADX implementations save/restore `r12`–`r15`, never touch `rbx`, `rbp`, `rdi`, or `rsi`, and clobber `rax`, `rcx`, `rdx`, `r8`–`r11`.
   - **All 28 internal call sites** rely on **`rdi`** surviving across `call <Pfx>_raw*` (immediately executing `sub rdi, 8`, `mov [rdi+4], ...`, or `mov rsi, rdi` after the call; transitive callers such as `add_l1ms2n` also read `rdi` after `call Fr_toMontgomery`).
   - **16 of the 28 internal call sites** (`toMontgomeryLong`, `toNormalLong`, `toLongNormal_fromMontgomery`, `square_l1n`, `square_l1m`, `mul_l1ns2m`, `mul_l1ms2m`, `mul_s1ml2n`, `mul_s1ml2m`, `mul_l1nl2n`, `mul_l1nl2m`, `mul_l1ml2n`, `mul_l1ml2m`) also rely on **`rsi`** surviving across the call (immediately executing `sub rsi, 8` afterwards).
   - All four dispatched functions return `void`; no caller reads `rax` or flags returned by them.
   - No `xmm` registers are used anywhere in `build/fr.asm` or `build/fq.asm`, and external C/C++ callers treat `xmm0`–`xmm15` as caller-saved per SysV ABI.
   - **Solution**: Both `<Pfx>_dispatch_init` and every `<Pfx>_raw*_generic_wrap` trampoline save and restore **all 9 caller-saved GPRs** (`rax`, `rcx`, `rdx`, `rsi`, `rdi`, `r8`, `r9`, `r10`, `r11`) plus `rbp`, which is a strict superset of what the ADX implementations preserve.

2. **Dynamic 16-byte stack alignment**:
   - Many internal callers (e.g., `toMontgomeryLong`, `toNormalLong`, `toLongNormal_fromMontgomery`, `square_l1n` first call, `square_l1m`, `mul_l1ns2m`, `mul_l1ms2m`, `mul_s1ml2n`, `mul_s1ml2m`, `mul_l1nl2n` first call, `mul_l1nl2m`, `mul_l1ml2n`, `mul_l1ml2m`) invoke `call <Pfx>_raw*` with **no** preceding `push`, so when reached from C (`rsp % 16 == 8`), the callee is entered with `rsp % 16 == 0` (misaligned by 8 bytes relative to SysV ABI). Other callers (`Fr_rawToMontgomery`, `mul_l1ns2n`, direct C calls) enter with `rsp % 16 == 8`.
   - **Solution**: Both `<Pfx>_dispatch_init` and all `<Pfx>_raw*_generic_wrap` trampolines save `rbp`, copy `rsp` to `rbp`, push the 9 caller-saved GPRs (72 bytes), execute `and rsp, -16` so `rsp % 16 == 0` right before `call` (guaranteeing `rsp % 16 == 8` on entry to C++/GMP), and restore via `lea rsp, [rbp - 72]` followed by the 9 `pop`s and `pop rbp`.

### 5. Reproducible Assembly Patch Script

`tools/patch_asm_adx_dispatch.js` reproduces the exact transformation on freshly ffiasm-generated `build/fr.asm` and `build/fq.asm` files:
- Verifies that every `adcx`/`adox`/`mulx` instruction in the input lies strictly inside the four expected functions (fails loudly if a future ffiasm regeneration adds ADX/BMI2 instructions elsewhere).
- Idempotent; supports `--check` to verify committed `.asm` files remain patched.

## Files Touched

### Commit 1 (`fix: add missing <cstdint> includes for GCC 13+`)
- `src/binfile_utils.hpp`, `src/binfile_utils.cpp`
- `src/groth16.hpp`, `src/groth16.cpp`
- `src/prover.cpp`
- `src/random_generator.hpp`
- `src/verifier.cpp`
- `src/wtns_utils.hpp`
- `src/zkey_utils.hpp`, `src/zkey_utils.cpp`

### Commit 2 (`feat(x86_64): add runtime CPU dispatch for ADX/BMI2 field assembly`)
- `src/x86_64_cpu_dispatch.hpp` — shared header-only `CPUID` (BMI2 + ADX) + `RAPIDSNARK_FORCE_GENERIC=1` detection and lock-free one-time atomic init helper.
- `src/fr_x86_64_dispatch.cpp` — `Fr` dispatch predicate and anonymous-namespace-isolated generic C++ fallbacks (`Fr_rawMMul_generic`, `Fr_rawMSquare_generic`, `Fr_rawMMul1_generic`, `Fr_rawFromMontgomery_generic`).
- `src/fq_x86_64_dispatch.cpp` — `Fq` dispatch predicate and anonymous-namespace-isolated generic C++ fallbacks (`Fq_rawMMul_generic`, `Fq_rawMSquare_generic`, `Fq_rawMMul1_generic`, `Fq_rawFromMontgomery_generic`).
- `src/CMakeLists.txt` — adds `fr_x86_64_dispatch.cpp` / `fq_x86_64_dispatch.cpp` to `FR_SOURCES` / `FQ_SOURCES` only when `USE_ASM` is enabled and `ARCH` matches `x86_64` (`USE_ASM=NO` and `arm64` unchanged).
- `tools/patch_asm_adx_dispatch.js` — reproducible, idempotent script to patch freshly generated `build/*.asm` files (with `--check` verification).
- `build/fr.asm`, `build/fq.asm` — patched with runtime dispatch thunks, lazy resolver stubs, generic C++ ABI-bridging trampolines, and `.data` pointer tables.
- `PATCH-NOTES.md` — this document.

## How to Test

### 1. Build (x86_64 Linux)
```sh
make host
```
(Also verify `make host_linux_x86_64_static`, `make host_linux_x86_64_embeddable`, and `make host_noasm` if desired.)

### 2. Run prover and verifier (default path: ADX/BMI2 on newer CPUs, automatic generic fallback on non-ADX CPUs)
```sh
package/bin/prover testdata/circuit_final.zkey testdata/witness.wtns proof.json public.json
package/bin/verifier testdata/verification_key.json public.json proof.json
```

### 3. Force generic fallback on ADX/BMI2 hardware
```sh
RAPIDSNARK_FORCE_GENERIC=1 package/bin/prover testdata/circuit_final.zkey testdata/witness.wtns proof_generic.json public_generic.json
RAPIDSNARK_FORCE_GENERIC=1 package/bin/verifier testdata/verification_key.json public_generic.json proof_generic.json
diff -u public.json public_generic.json
```
Note: Groth16 proofs include random blinding (`r`, `s`), so `proof.json` and `proof_generic.json` will differ while both verify as valid against `verification_key.json` and produce identical `public.json`.

### 4. Run unit tests (bit-identical raw field checks)
```sh
build_prover/src/test_prover
RAPIDSNARK_FORCE_GENERIC=1 build_prover/src/test_prover
```

### 5. Verify assembly patch script
```sh
node tools/patch_asm_adx_dispatch.js --check
```
