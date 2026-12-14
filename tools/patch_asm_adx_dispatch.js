#!/usr/bin/env node
"use strict";

// Patches ffiasm-generated x86_64 NASM field assembly (build/fr.asm, build/fq.asm)
// to add runtime CPU dispatch for the four functions that use ADX (adcx/adox)
// and BMI2 (mulx) instructions:
//   - <Pfx>_rawMMul
//   - <Pfx>_rawMSquare
//   - <Pfx>_rawMMul1
//   - <Pfx>_rawFromMontgomery
//
// Usage:
//   node tools/patch_asm_adx_dispatch.js                 # patches build/fr.asm and build/fq.asm
//   node tools/patch_asm_adx_dispatch.js path/to/fr.asm  # patches specified file(s)
//   node tools/patch_asm_adx_dispatch.js --check [...]   # verifies file(s) are patched and valid

const fs = require("fs");
const path = require("path");

const MARKER_BEGIN = "; BEGIN x86_64 ADX/BMI2 runtime dispatch";
const DISPATCHED_SUFFIXES = [
    "rawMMul",
    "rawMSquare",
    "rawMMul1",
    "rawFromMontgomery",
];
const ADX_BMI2_RE = /\b(adcx|adox|mulx)\b/i;

function detectPrefix(text, filePath) {
    const m = text.match(/^\s*extern\s+([A-Za-z_][A-Za-z0-9_]*)_fail\b/m);
    if (!m) {
        throw new Error(`${filePath}: could not detect field prefix (missing 'extern <Pfx>_fail')`);
    }
    return m[1];
}

function findAdxBmi2Functions(lines) {
    const found = new Map();
    let curLabel = "<top>";
    for (let i = 0; i < lines.length; i++) {
        const noComment = lines[i].replace(/;.*$/, "").trim();
        if (!noComment) continue;
        const lbl = noComment.match(/^([A-Za-z_][A-Za-z0-9_]*):(.*)$/);
        let body = noComment;
        if (lbl) {
            curLabel = lbl[1];
            body = lbl[2].trim();
        }
        if (body && ADX_BMI2_RE.test(body)) {
            found.set(curLabel, (found.get(curLabel) || 0) + 1);
        }
    }
    return found;
}

function verifyAdxBmi2Set(lines, expectedNames, filePath) {
    const found = findAdxBmi2Functions(lines);
    const expectedSet = new Set(expectedNames);
    const unexpected = [...found.keys()].filter((k) => !expectedSet.has(k));
    if (unexpected.length > 0) {
        throw new Error(
            `${filePath}: found ADX/BMI2 instructions in unexpected label(s): ${unexpected.join(", ")}`
        );
    }
    const missing = expectedNames.filter((k) => !found.has(k));
    if (missing.length > 0) {
        throw new Error(
            `${filePath}: expected ADX/BMI2 instructions not found in: ${missing.join(", ")}`
        );
    }
}

function buildExternsBlock(pfx) {
    return [
        `; BEGIN x86_64 ADX/BMI2 runtime dispatch externs`,
        `        extern ${pfx}_x86_64_use_adx_bmi2`,
        ...DISPATCHED_SUFFIXES.map((s) => `        extern ${pfx}_${s}_generic`),
        `; END x86_64 ADX/BMI2 runtime dispatch externs`,
    ].join("\n");
}

function buildGenericWrapper(pfx, suffix) {
    const fn = `${pfx}_${suffix}`;
    return [
        `${fn}_generic_wrap:`,
        `        push    rbp`,
        `        mov     rbp, rsp`,
        `        push    rax`,
        `        push    rcx`,
        `        push    rdx`,
        `        push    rsi`,
        `        push    rdi`,
        `        push    r8`,
        `        push    r9`,
        `        push    r10`,
        `        push    r11`,
        `        and     rsp, -16`,
        `%ifdef PIC`,
        `        call    ${fn}_generic WRT ..plt`,
        `%else`,
        `        call    ${fn}_generic`,
        `%endif`,
        `        lea     rsp, [rbp - 72]`,
        `        pop     r11`,
        `        pop     r10`,
        `        pop     r9`,
        `        pop     r8`,
        `        pop     rdi`,
        `        pop     rsi`,
        `        pop     rdx`,
        `        pop     rcx`,
        `        pop     rax`,
        `        pop     rbp`,
        `        ret`,
    ].join("\n");
}

function buildTextDispatchBlock(pfx) {
    const thunks = DISPATCHED_SUFFIXES.map(
        (s) => `${pfx}_${s}:\n        jmp     qword [${pfx}_${s}_ptr]`
    ).join("\n\n");

    const resolvers = DISPATCHED_SUFFIXES.map(
        (s) =>
            `${pfx}_${s}_resolve:\n` +
            `        call    ${pfx}_dispatch_init\n` +
            `        jmp     qword [${pfx}_${s}_ptr]`
    ).join("\n\n");

    const installAdx = DISPATCHED_SUFFIXES.map(
        (s) =>
            `        lea     rax, [${pfx}_${s}_adx]\n` +
            `        mov     [${pfx}_${s}_ptr], rax`
    ).join("\n");

    const installGeneric = DISPATCHED_SUFFIXES.map(
        (s) =>
            `        lea     rax, [${pfx}_${s}_generic_wrap]\n` +
            `        mov     [${pfx}_${s}_ptr], rax`
    ).join("\n");

    const wrappers = DISPATCHED_SUFFIXES.map((s) => buildGenericWrapper(pfx, s)).join("\n\n");

    return [
        MARKER_BEGIN,
        `; Global entry points indirect through 8-byte aligned pointers in .data.`,
        `; On first call, the pointer targets a resolver stub that checks CPUID`,
        `; (and RAPIDSNARK_FORCE_GENERIC=1) once via ${pfx}_x86_64_use_adx_bmi2,`,
        `; installs either the ADX/BMI2 asm implementations or the generic C++`,
        `; wrappers into all four slots, and tail-jumps to the chosen target.`,
        ``,
        thunks,
        ``,
        resolvers,
        ``,
        `${pfx}_dispatch_init:`,
        `        push    rbp`,
        `        mov     rbp, rsp`,
        `        push    rax`,
        `        push    rcx`,
        `        push    rdx`,
        `        push    rsi`,
        `        push    rdi`,
        `        push    r8`,
        `        push    r9`,
        `        push    r10`,
        `        push    r11`,
        `        and     rsp, -16`,
        `%ifdef PIC`,
        `        call    ${pfx}_x86_64_use_adx_bmi2 WRT ..plt`,
        `%else`,
        `        call    ${pfx}_x86_64_use_adx_bmi2`,
        `%endif`,
        `        test    eax, eax`,
        `        jz      ${pfx}_dispatch_use_generic`,
        installAdx,
        `        jmp     ${pfx}_dispatch_init_done`,
        ``,
        `${pfx}_dispatch_use_generic:`,
        installGeneric,
        ``,
        `${pfx}_dispatch_init_done:`,
        `        lea     rsp, [rbp - 72]`,
        `        pop     r11`,
        `        pop     r10`,
        `        pop     r9`,
        `        pop     r8`,
        `        pop     rdi`,
        `        pop     rsi`,
        `        pop     rdx`,
        `        pop     rcx`,
        `        pop     rax`,
        `        pop     rbp`,
        `        ret`,
        ``,
        `; Generic C++ fallback trampolines.`,
        `; Internal callers in this file rely on rdi (and often rsi) surviving across`,
        `; calls to rawMMul/rawMSquare/rawMMul1/rawFromMontgomery, and may enter with`,
        `; rsp either 0 mod 16 or 8 mod 16. Save all caller-saved GPRs and dynamically`,
        `; align rsp to 16 bytes before calling into C++.`,
        ``,
        wrappers,
        `; END x86_64 ADX/BMI2 runtime dispatch`,
    ].join("\n");
}

function buildDataTableBlock(pfx) {
    return [
        `; BEGIN x86_64 ADX/BMI2 runtime dispatch table`,
        `        align   8`,
        ...DISPATCHED_SUFFIXES.map(
            (s) => `${pfx}_${s}_ptr:\n        dq      ${pfx}_${s}_resolve`
        ),
        `; END x86_64 ADX/BMI2 runtime dispatch table`,
    ].join("\n");
}

function processFile(filePath, checkOnly) {
    const orig = fs.readFileSync(filePath, "utf8");
    const eol = orig.includes("\r\n") ? "\r\n" : "\n";
    const text = orig.replace(/\r\n/g, "\n");
    const pfx = detectPrefix(text, filePath);
    const lines = text.split("\n");

    const alreadyPatched = text.includes(MARKER_BEGIN);
    if (alreadyPatched) {
        verifyAdxBmi2Set(
            lines,
            DISPATCHED_SUFFIXES.map((s) => `${pfx}_${s}_adx`),
            filePath
        );
        console.log(`${filePath}: already patched (${pfx}); verified OK`);
        return;
    }

    if (checkOnly) {
        throw new Error(`${filePath}: NOT patched for x86_64 ADX/BMI2 runtime dispatch`);
    }

    verifyAdxBmi2Set(
        lines,
        DISPATCHED_SUFFIXES.map((s) => `${pfx}_${s}`),
        filePath
    );

    const out = [];
    let insertedExterns = false;
    let insertedTextDispatch = false;
    const renamed = new Set();

    const failExternRe = new RegExp(`^\\s*extern\\s+${pfx}_fail\\b`);
    const labelRenameMap = new Map(
        DISPATCHED_SUFFIXES.map((s) => [`${pfx}_${s}:`, `${pfx}_${s}_adx:`])
    );

    for (let i = 0; i < lines.length; i++) {
        const line = lines[i];
        const trimmed = line.trim();

        if (!insertedExterns && failExternRe.test(line)) {
            out.push(line);
            out.push(buildExternsBlock(pfx));
            insertedExterns = true;
            continue;
        }

        if (labelRenameMap.has(trimmed)) {
            if (renamed.has(trimmed)) {
                throw new Error(`${filePath}: duplicate label definition '${trimmed}'`);
            }
            renamed.add(trimmed);
            out.push(line.replace(trimmed, labelRenameMap.get(trimmed)));
            continue;
        }

        if (!insertedTextDispatch && /^\s*section\s+\.data\b/.test(line)) {
            out.push(buildTextDispatchBlock(pfx));
            out.push("");
            out.push(line);
            insertedTextDispatch = true;
            continue;
        }

        out.push(line);
    }

    if (!insertedExterns) {
        throw new Error(`${filePath}: did not find 'extern ${pfx}_fail'`);
    }
    if (!insertedTextDispatch) {
        throw new Error(`${filePath}: did not find 'section .data'`);
    }
    if (renamed.size !== DISPATCHED_SUFFIXES.length) {
        const missing = [...labelRenameMap.keys()].filter((k) => !renamed.has(k));
        throw new Error(`${filePath}: missing label definitions: ${missing.join(", ")}`);
    }

    // Trim trailing blank lines before appending the .data dispatch table cleanly.
    while (out.length > 0 && out[out.length - 1] === "") {
        out.pop();
    }
    out.push("");
    out.push(buildDataTableBlock(pfx));
    out.push("");

    const resultLines = out.join("\n").split("\n");
    verifyAdxBmi2Set(
        resultLines,
        DISPATCHED_SUFFIXES.map((s) => `${pfx}_${s}_adx`),
        filePath
    );

    fs.writeFileSync(filePath, out.join(eol), "utf8");
    console.log(`${filePath}: patched successfully (${pfx})`);
}

function main() {
    const args = process.argv.slice(2);
    let checkOnly = false;
    const files = [];

    for (const arg of args) {
        if (arg === "--check") {
            checkOnly = true;
        } else if (arg === "-h" || arg === "--help") {
            console.log(
                "Usage: node tools/patch_asm_adx_dispatch.js [--check] [file.asm ...]\n" +
                "Defaults to build/fr.asm and build/fq.asm when no files are given."
            );
            process.exit(0);
        } else {
            files.push(arg);
        }
    }

    if (files.length === 0) {
        const repoRoot = path.resolve(__dirname, "..");
        files.push(path.join(repoRoot, "build", "fr.asm"));
        files.push(path.join(repoRoot, "build", "fq.asm"));
    }

    for (const f of files) {
        processFile(f, checkOnly);
    }
}

main();
