/**
 * Checks that the prover answers malformed zkeys and witnesses with an error code
 * instead of reading or writing outside its buffers, and that a prover made from
 * a zkey file keeps working after the call that made it returns.
 *
 * Run it as
 * ./test_input_validation <zkey_file> <wtns_file> <verification_key_file>
 * with a valid zkey and witness, from which it makes the malformed ones.
 * Return 0 if every check passes.
 *
 * AddressSanitizer also catches out-of-bounds accesses that don't crash, but it
 * can't see into the assembly field arithmetic: build with USE_ASM=OFF for that.
 */

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "prover.h"
#include "verifier.h"

namespace {

typedef std::vector<char> Bytes;

int failures = 0;

void check(bool ok, const std::string &what)
{
    std::printf("%s %s\n", ok ? "ok    " : "FAILED", what.c_str());

    if (!ok) {
        failures++;
    }
}

Bytes readFile(const char *path)
{
    std::ifstream file(path, std::ios::binary);

    if (!file) {
        throw std::runtime_error(std::string("Can't open ") + path);
    }

    return Bytes(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

template <typename T>
T get(const Bytes &bytes, size_t pos)
{
    if (pos > bytes.size() || bytes.size() - pos < sizeof(T)) {
        throw std::runtime_error("Read past the end of a test file");
    }

    T value;
    std::memcpy(&value, bytes.data() + pos, sizeof(T));
    return value;
}

template <typename T>
void put(Bytes &bytes, size_t pos, T value)
{
    if (pos > bytes.size() || bytes.size() - pos < sizeof(T)) {
        throw std::runtime_error("Write past the end of a test file");
    }

    std::memcpy(&bytes[pos], &value, sizeof(T));
}

template <typename T>
void append(Bytes &bytes, T value)
{
    bytes.resize(bytes.size() + sizeof(T));
    put(bytes, bytes.size() - sizeof(T), value);
}

// Where the data of the first section of a type starts, in a zkey or wtns file:
// a 4-byte type, a version and a section count, then sections, each a type, a
// 64-bit size and the data.
size_t sectionDataPos(const Bytes &bytes, uint32_t type)
{
    const uint32_t count = get<uint32_t>(bytes, 8);
    size_t pos = 12;

    for (uint32_t i = 0; i < count; i++) {
        const uint64_t size = get<uint64_t>(bytes, pos + 4);

        if (get<uint32_t>(bytes, pos) == type) {
            return pos + 12;
        }

        pos += 12 + size;
    }

    throw std::runtime_error("No section " + std::to_string(type) + " in a test file");
}

// A zkey or wtns file split into sections, to change and put back together.
class BinFile
{
    struct Section {
        uint32_t type;
        Bytes data;
    };

    Bytes typeAndVersion;
    std::vector<Section> sections;

public:
    explicit BinFile(const Bytes &bytes)
        : typeAndVersion(bytes.begin(), bytes.begin() + 8)
    {
        const uint32_t count = get<uint32_t>(bytes, 8);
        size_t pos = 12;

        for (uint32_t i = 0; i < count; i++) {
            Section section;
            section.type = get<uint32_t>(bytes, pos);
            const uint64_t size = get<uint64_t>(bytes, pos + 4);
            pos += 12;

            if (size > bytes.size() - pos) {
                throw std::runtime_error("Truncated test file");
            }

            section.data.assign(bytes.begin() + pos, bytes.begin() + pos + size);
            sections.push_back(section);
            pos += size;
        }
    }

    Bytes &section(uint32_t type)
    {
        for (size_t i = 0; i < sections.size(); i++) {
            if (sections[i].type == type) {
                return sections[i].data;
            }
        }

        throw std::runtime_error("No section " + std::to_string(type) + " in a test file");
    }

    const Bytes &section(uint32_t type) const
    {
        return const_cast<BinFile *>(this)->section(type);
    }

    void remove(uint32_t type)
    {
        for (size_t i = 0; i < sections.size(); i++) {
            if (sections[i].type == type) {
                sections.erase(sections.begin() + i);
                return;
            }
        }
    }

    Bytes bytes() const
    {
        Bytes bytes(typeAndVersion);
        append<uint32_t>(bytes, sections.size());

        for (size_t i = 0; i < sections.size(); i++) {
            append<uint32_t>(bytes, sections[i].type);
            append<uint64_t>(bytes, sections[i].data.size());
            bytes.insert(bytes.end(), sections[i].data.begin(), sections[i].data.end());
        }

        return bytes;
    }
};

struct Result {
    int         code;
    std::string proof;
    std::string publicSignals;
    std::string error;
};

Result prove(const Bytes &zkey, const Bytes &wtns)
{
    // Exactly-sized copies, so that AddressSanitizer flags a read past the end.
    std::vector<char> zkeyCopy(zkey), wtnsCopy(wtns);
    std::vector<char> proof(1 << 16), publicSignals(1 << 16), error(256);
    unsigned long long proofSize = proof.size();
    unsigned long long publicSize = publicSignals.size();
    const char empty[1] = {0};

    Result result;
    result.code = groth16_prover(
            zkeyCopy.empty() ? empty : zkeyCopy.data(), zkeyCopy.size(),
            wtnsCopy.empty() ? empty : wtnsCopy.data(), wtnsCopy.size(),
            proof.data(), &proofSize, publicSignals.data(), &publicSize,
            error.data(), error.size());
    result.proof = proof.data();
    result.publicSignals = publicSignals.data();
    result.error = error.data();
    return result;
}

bool verifies(const std::string &proof, const std::string &publicSignals, const std::string &verificationKey)
{
    char error[256] = {0};

    return groth16_verify(proof.c_str(), publicSignals.c_str(), verificationKey.c_str(), error, sizeof error)
           == VERIFIER_VALID_PROOF;
}

void expectError(const std::string &what, const Bytes &zkey, const Bytes &wtns, int expectedCode)
{
    const Result result = prove(zkey, wtns);

    check(result.code == expectedCode && !result.error.empty(),
          what + ": returns " + std::to_string(result.code) + " (" + result.error + ")");
}

void testValidInputs(const Bytes &zkey, const Bytes &wtns, const std::string &verificationKey)
{
    const Result result = prove(zkey, wtns);

    check(result.code == PROVER_OK && verifies(result.proof, result.publicSignals, verificationKey),
          "a valid zkey and witness give a proof that verifies");
}

void testProverFromFile(const char *zkeyPath, const Bytes &wtns, const std::string &verificationKey)
{
    char error[256] = {0};
    void *prover = NULL;

    check(groth16_prover_create_zkey_file(&prover, "does-not-exist.zkey", error, sizeof error) == PROVER_ERROR,
          "a prover can't be made from a missing zkey file");
    check(groth16_prover_create_zkey_file(&prover, NULL, error, sizeof error) == PROVER_ERROR,
          "a prover can't be made from a null zkey file path");

    const int code = groth16_prover_create_zkey_file(&prover, zkeyPath, error, sizeof error);
    check(code == PROVER_OK, "a prover is made from the zkey file");

    if (code != PROVER_OK) {
        return;
    }

    std::string proofs[2];

    for (int i = 0; i < 2; i++) {
        std::vector<char> proof(1 << 16), publicSignals(1 << 16);
        unsigned long long proofSize = proof.size();
        unsigned long long publicSize = publicSignals.size();

        const int result = groth16_prover_prove(prover, wtns.data(), wtns.size(), proof.data(), &proofSize,
                                                publicSignals.data(), &publicSize, error, sizeof error);
        check(result == PROVER_OK && verifies(proof.data(), publicSignals.data(), verificationKey),
              "the prover made from the zkey file gives a proof that verifies, time " + std::to_string(i + 1));
        proofs[i] = proof.data();
    }

    // Each proof is blinded with new random values.
    check(proofs[0] != proofs[1], "two proofs of the same witness differ");

    groth16_prover_destroy(prover);
}

void testMalformedZkeys(const Bytes &zkey, const Bytes &wtns)
{
    const BinFile valid(zkey);
    const Bytes &header = valid.section(2);
    const Bytes &coefs = valid.section(4);

    // The header's layout for BN254: n8q, q, n8r, r, nVars, nPublic, domainSize.
    check(get<uint32_t>(header, 0) == 32 && get<uint32_t>(header, 36) == 32, "the test zkey is for BN254");

    const uint32_t nVars = get<uint32_t>(header, 72);
    const uint32_t domainSize = get<uint32_t>(header, 80);
    const uint32_t nCoefs = get<uint32_t>(coefs, 0);
    const size_t g1Size = 64;
    const size_t g2Size = 128;

    struct Case {
        const char *what;
        std::function<void(BinFile &)> change;
    };

    const Case cases[] = {
        // Each coefficient is m, c and s, then a value.
        {"a coefficient for a matrix other than A and B",
         [&](BinFile &f) { put<uint32_t>(f.section(4), 4, 2); }},
        {"a coefficient with a constraint past the domain",
         [&](BinFile &f) { put<uint32_t>(f.section(4), 8, domainSize); }},
        {"a coefficient with a signal past the last",
         [&](BinFile &f) { put<uint32_t>(f.section(4), 12, nVars); }},
        {"a coefficient count that is one too many",
         [&](BinFile &f) { put<uint32_t>(f.section(4), 0, nCoefs + 1); }},
        {"a coefficients section that ends inside a coefficient",
         [&](BinFile &f) { f.section(4).push_back(0); }},
        {"a pointsA section one point short",
         [&](BinFile &f) { f.section(5).resize(f.section(5).size() - g1Size); }},
        {"a pointsB1 section one point long",
         [&](BinFile &f) { f.section(6).resize(f.section(6).size() + g1Size); }},
        {"a pointsB2 section one point short",
         [&](BinFile &f) { f.section(7).resize(f.section(7).size() - g2Size); }},
        {"a pointsC section one point short",
         [&](BinFile &f) { f.section(8).resize(f.section(8).size() - g1Size); }},
        {"a pointsH section one point short",
         [&](BinFile &f) { f.section(9).resize(f.section(9).size() - g1Size); }},
        {"no pointsH section",
         [&](BinFile &f) { f.remove(9); }},
        {"as many public signals as signals",
         [&](BinFile &f) { put<uint32_t>(f.section(2), 76, nVars); }},
        {"a domain size that isn't a power of two",
         [&](BinFile &f) {
             put<uint32_t>(f.section(2), 80, domainSize - 1);
             f.section(9).resize((domainSize - 1) * g1Size);
         }},
        {"a domain size of zero",
         [&](BinFile &f) {
             put<uint32_t>(f.section(2), 80, 0);
             f.section(9).clear();
         }},
        {"a base field other than BN254's",
         [&](BinFile &f) { f.section(2)[4] ^= 1; }},
        {"a scalar field other than BN254's",
         [&](BinFile &f) { f.section(2)[40] ^= 1; }},
        {"a base field element size other than 32 bytes",
         [&](BinFile &f) { put<uint32_t>(f.section(2), 0, 48); }},
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        BinFile changed(valid);
        cases[i].change(changed);
        expectError(std::string("a zkey with ") + cases[i].what, changed.bytes(), wtns, PROVER_ERROR);
    }

    // Sizes in the section table that no longer match the file.
    Bytes truncated(zkey.begin(), zkey.end() - 1);
    expectError("a zkey whose last section runs past its end", truncated, wtns, PROVER_ERROR);

    Bytes wrapping(zkey);
    const size_t pointsH = sectionDataPos(zkey, 9);
    put<uint64_t>(wrapping, pointsH - 8, (uint64_t)0 - pointsH + 12);
    expectError("a zkey with a section size that wraps around", wrapping, wtns, PROVER_ERROR);

    expectError("an empty zkey", Bytes(), wtns, PROVER_ERROR);

    unsigned long long publicSize = 0;
    char error[256] = {0};
    check(groth16_public_size_for_zkey_buf(truncated.data(), truncated.size(), &publicSize, error, sizeof error)
          == PROVER_ERROR, "the public size of a truncated zkey is an error");
    check(groth16_public_size_for_zkey_buf(NULL, 0, &publicSize, error, sizeof error) == PROVER_ERROR,
          "the public size of a null zkey is an error");
}

void testMalformedWitnesses(const Bytes &zkey, const Bytes &wtns)
{
    const BinFile valid(wtns);
    const Bytes &header = valid.section(1);

    // The header: n8, the prime, nVars.
    check(get<uint32_t>(header, 0) == 32, "the test witness has 32-byte values");

    const uint32_t nVars = get<uint32_t>(header, 36);
    const size_t valueSize = 32;

    struct Case {
        const char *what;
        int expectedCode;
        std::function<void(BinFile &)> change;
    };

    const Case cases[] = {
        {"one value too few", PROVER_INVALID_WITNESS_LENGTH,
         [&](BinFile &f) { f.section(2).resize(f.section(2).size() - valueSize); }},
        {"one value only", PROVER_INVALID_WITNESS_LENGTH,
         [&](BinFile &f) { f.section(2).resize(valueSize); }},
        {"one value too many", PROVER_INVALID_WITNESS_LENGTH,
         [&](BinFile &f) { f.section(2).resize(f.section(2).size() + valueSize); }},
        {"a header that counts one value too many", PROVER_INVALID_WITNESS_LENGTH,
         [&](BinFile &f) { put<uint32_t>(f.section(1), 36, nVars + 1); }},
        {"40-byte values", PROVER_ERROR,
         [&](BinFile &f) {
             // The same prime, padded with zeros, so only the value size is wrong.
             Bytes &h = f.section(1);
             put<uint32_t>(h, 0, 40);
             h.insert(h.begin() + 36, 8, 0);
             f.section(2).resize(nVars * 40);
         }},
        {"a prime other than BN254's", PROVER_ERROR,
         [&](BinFile &f) { f.section(1)[4] ^= 1; }},
        {"no values section", PROVER_ERROR,
         [&](BinFile &f) { f.remove(2); }},
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        BinFile changed(valid);
        cases[i].change(changed);
        expectError(std::string("a witness with ") + cases[i].what, zkey, changed.bytes(), cases[i].expectedCode);
    }

    Bytes truncated(wtns.begin(), wtns.end() - 1);
    expectError("a witness whose values run past its end", zkey, truncated, PROVER_ERROR);

    Bytes wrapping(wtns);
    const size_t values = sectionDataPos(wtns, 2);
    put<uint64_t>(wrapping, values - 8, (uint64_t)0 - values + 12);
    expectError("a witness with a section size that wraps around", zkey, wrapping, PROVER_ERROR);
}

void testVerifierErrors()
{
    char error[8];
    std::memset(error, 'x', sizeof error);

    const int code = groth16_verify("not json", "[]", "{}", error, sizeof error);
    check(code == VERIFIER_ERROR && std::memchr(error, '\0', sizeof error) != NULL,
          "a verifier error that doesn't fit its buffer is cut short and NUL-terminated");

    check(groth16_verify(NULL, "[]", "{}", error, sizeof error) == VERIFIER_ERROR,
          "the verifier returns an error for a null proof");
}

} // namespace

int
main(int argc, char **argv)
{
    if (argc != 4) {
        std::fprintf(stderr, "Usage: %s <zkey_file> <wtns_file> <verification_key_file>\n", argv[0]);
        return 1;
    }

    try {
        const Bytes zkey = readFile(argv[1]);
        const Bytes wtns = readFile(argv[2]);
        const Bytes verificationKeyBytes = readFile(argv[3]);
        const std::string verificationKey(verificationKeyBytes.begin(), verificationKeyBytes.end());

        testValidInputs(zkey, wtns, verificationKey);
        testProverFromFile(argv[1], wtns, verificationKey);
        testMalformedZkeys(zkey, wtns);
        testMalformedWitnesses(zkey, wtns);
        testVerifierErrors();

    } catch (std::exception &e) {
        std::printf("FAILED %s\n", e.what());
        return 1;
    }

    std::printf("%d checks failed\n", failures);

    return failures == 0 ? 0 : 1;
}
