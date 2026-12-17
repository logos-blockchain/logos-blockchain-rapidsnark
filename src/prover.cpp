#include <gmp.h>
#include <string>
#include <cstring>
#include <cstdarg>
#include <stdexcept>
#include <alt_bn128.hpp>
#include <nlohmann/json.hpp>
#include "prover.h"
#include "groth16.hpp"
#include "zkey_utils.hpp"
#include "wtns_utils.hpp"
#include "binfile_utils.hpp"
#include "fileloader.hpp"

using json = nlohmann::json;


class InvalidWitnessLengthException : public std::invalid_argument
{
public:
    explicit InvalidWitnessLengthException(const std::string &msg)
        : std::invalid_argument(msg) {}
};

static void
CopyError(
    char                 *error_msg,
    size_t                error_msg_maxsize,
    const std::exception &e)
{
    if (!error_msg || error_msg_maxsize == 0) return;
    std::snprintf(error_msg, error_msg_maxsize, "%s", e.what());
}

static void
CopyErrorFmt(
    char               *error_msg,
    unsigned long long  error_msg_maxsize,
    const char         *format,
    ...) __attribute__((format(printf, 3, 4)));

static void
CopyErrorFmt(
    char               *error_msg,
    unsigned long long  error_msg_maxsize,
    const char         *format,
    ...)
{
    if (!error_msg || error_msg_maxsize == 0) return;

    va_list args;
    va_start(args, format);
    std::vsnprintf(error_msg, error_msg_maxsize, format, args);
    va_end(args);
}

static unsigned long long
ProofBufferMinSize()
{
    return 810;
}

static unsigned long long
PublicBufferMinSize(unsigned long long count)
{
    return count * 82 + 4;
}

// The orders of BN254's base field (q) and scalar field (r).
static const char Bn254Q[] = "21888242871839275222246405745257275088696311157297823662689037894645226208583";
static const char Bn254R[] = "21888242871839275222246405745257275088548364400416034343698204186575808495617";

static bool
PrimeEquals(mpz_srcptr prime, const char *expected)
{
    mpz_t value;

    mpz_init(value);
    mpz_set_str(value, expected, 10);

    const bool is_equal = (mpz_cmp(prime, value) == 0);

    mpz_clear(value);

    return is_equal;
}

static bool
PrimeIsValid(mpz_srcptr prime)
{
    return PrimeEquals(prime, Bn254R);
}

static void
CheckSectionSize(BinFileUtils::BinFile &zkey, uint32_t section, uint64_t expectedSize)
{
    const uint64_t size = zkey.getSectionSize(section);

    if (size != expectedSize) {
        throw std::invalid_argument("Invalid zkey: section " + std::to_string(section) + " has "
                                    + std::to_string(size) + " bytes, expected "
                                    + std::to_string(expectedSize));
    }
}

// The prover reads the zkey's sections in place, without bounds checks, so check
// that each holds exactly what the header says before the prover uses it.
static void
CheckZkey(BinFileUtils::BinFile &zkey, const ZKeyUtils::Header &header)
{
    if (header.n8q != sizeof(AltBn128::F1Element) || !PrimeEquals(header.qPrime, Bn254Q) ||
        header.n8r != sizeof(AltBn128::FrElement) || !PrimeIsValid(header.rPrime)) {
        throw std::invalid_argument("zkey curve not supported");
    }

    if (header.nPublic >= header.nVars) {
        throw std::invalid_argument("Invalid zkey: " + std::to_string(header.nPublic) + " public signals but only "
                                    + std::to_string(header.nVars) + " signals");
    }

    const uint64_t nVars = header.nVars;
    const uint64_t nPrivate = header.nVars - header.nPublic - 1;
    const uint64_t g1Size = sizeof(AltBn128::G1PointAffine);
    const uint64_t g2Size = sizeof(AltBn128::G2PointAffine);

    // A count of coefficients followed by the coefficients.
    CheckSectionSize(zkey, 4, sizeof(uint32_t) + header.nCoefs * sizeof(Groth16::Coef<AltBn128::Engine>));

    uint32_t nCoefs;
    std::memcpy(&nCoefs, zkey.getSectionData(4), sizeof(nCoefs));

    if (nCoefs != header.nCoefs) {
        throw std::invalid_argument("Invalid zkey: it counts " + std::to_string(nCoefs) + " coefficients but holds "
                                    + std::to_string(header.nCoefs));
    }

    CheckSectionSize(zkey, 5, nVars * g1Size);                // pointsA
    CheckSectionSize(zkey, 6, nVars * g1Size);                // pointsB1
    CheckSectionSize(zkey, 7, nVars * g2Size);                // pointsB2
    CheckSectionSize(zkey, 8, nPrivate * g1Size);             // pointsC
    CheckSectionSize(zkey, 9, header.domainSize * g1Size);    // pointsH
}

static std::string
BuildPublicString(AltBn128::FrElement *wtnsData, uint32_t nPublic)
{
    json jsonPublic;
    AltBn128::FrElement aux;
    for (u_int32_t i=1; i<= nPublic; i++) {
        AltBn128::Fr.toMontgomery(aux, wtnsData[i]);
        jsonPublic.push_back(AltBn128::Fr.toString(aux));
    }

    return jsonPublic.dump();
}

class Groth16Prover
{
    BinFileUtils::BinFile zkey;
    std::unique_ptr<ZKeyUtils::Header> zkeyHeader;
    std::unique_ptr<Groth16::Prover<AltBn128::Engine>> prover;

public:
    // Reads the zkey from the caller's buffer, which must outlive the prover.
    Groth16Prover(const void         *zkey_buffer,
                  unsigned long long  zkey_size)

        : zkey(zkey_buffer, zkey_size, "zkey", 1)
    {
        init();
    }

    // Maps the zkey file, which stays mapped for as long as the prover exists.
    explicit Groth16Prover(const std::string &zkey_file_path)

        : zkey(zkey_file_path, "zkey", 1)
    {
        init();
    }

private:
    void init()
    {
        zkeyHeader = ZKeyUtils::loadHeader(&zkey);

        CheckZkey(zkey, *zkeyHeader);

        prover = Groth16::makeProver<AltBn128::Engine>(
            zkeyHeader->nVars,
            zkeyHeader->nPublic,
            zkeyHeader->domainSize,
            zkeyHeader->nCoefs,
            zkeyHeader->vk_alpha1,
            zkeyHeader->vk_beta1,
            zkeyHeader->vk_beta2,
            zkeyHeader->vk_delta1,
            zkeyHeader->vk_delta2,
            zkey.getSectionData(4),    // Coefs
            zkey.getSectionData(5),    // pointsA
            zkey.getSectionData(6),    // pointsB1
            zkey.getSectionData(7),    // pointsB2
            zkey.getSectionData(8),    // pointsC
            zkey.getSectionData(9)     // pointsH1
        );
    }

public:
    void prove(const void         *wtns_buffer,
               unsigned long long  wtns_size,
               std::string        &stringProof,
               std::string        &stringPublic)
    {
        BinFileUtils::BinFile wtns(wtns_buffer, wtns_size, "wtns", 2);
        auto wtnsHeader = WtnsUtils::loadHeader(&wtns);

        if (zkeyHeader->nVars != wtnsHeader->nVars) {
            throw InvalidWitnessLengthException("Invalid witness length. Circuit: "
                                        + std::to_string(zkeyHeader->nVars)
                                        + ", witness: "
                                        + std::to_string(wtnsHeader->nVars));
        }

        if (wtnsHeader->n8 != sizeof(AltBn128::FrElement) || !PrimeIsValid(wtnsHeader->prime)) {
            throw std::invalid_argument("different wtns curve");
        }

        const uint64_t wtnsDataSize = wtns.getSectionSize(2);
        const uint64_t expectedDataSize = (uint64_t)zkeyHeader->nVars * sizeof(AltBn128::FrElement);

        if (wtnsDataSize != expectedDataSize) {
            throw InvalidWitnessLengthException("Invalid witness length. The witness holds "
                                        + std::to_string(wtnsDataSize)
                                        + " bytes of values, expected "
                                        + std::to_string(expectedDataSize));
        }

        AltBn128::FrElement *wtnsData = (AltBn128::FrElement *)wtns.getSectionData(2);

        auto proof = prover->prove(wtnsData);

        stringProof = proof->toJson().dump();
        stringPublic = BuildPublicString(wtnsData, zkeyHeader->nPublic);
    }
};

int
groth16_public_size_for_zkey_buf(
    const void          *zkey_buffer,
    unsigned long long   zkey_size,
    unsigned long long  *public_size,
    char                *error_msg,
    unsigned long long   error_msg_maxsize)
{
    try {
        if (zkey_buffer == NULL) {
            throw std::invalid_argument("Null zkey buffer");
        }

        if (public_size == NULL) {
            throw std::invalid_argument("Null public size");
        }

        BinFileUtils::BinFile zkey(zkey_buffer, zkey_size, "zkey", 1);
        auto zkeyHeader = ZKeyUtils::loadHeader(&zkey);

        *public_size = PublicBufferMinSize(zkeyHeader->nPublic);

    } catch (std::exception& e) {
        CopyError(error_msg, error_msg_maxsize, e);
        return PROVER_ERROR;

    } catch (...) {
        CopyErrorFmt(error_msg, error_msg_maxsize, "unknown error");
        return PROVER_ERROR;
    }

    return PROVER_OK;
}

int
groth16_public_size_for_zkey_file(
    const char          *zkey_fname,
    unsigned long long  *public_size,
    char                *error_msg,
    unsigned long long   error_msg_maxsize)
{
    try {
        if (zkey_fname == NULL) {
            throw std::invalid_argument("Null zkey file name");
        }

        if (public_size == NULL) {
            throw std::invalid_argument("Null public size");
        }

        auto zkey = BinFileUtils::openExisting(zkey_fname, "zkey", 1);
        auto zkeyHeader = ZKeyUtils::loadHeader(zkey.get());

        *public_size = PublicBufferMinSize(zkeyHeader->nPublic);

    } catch (std::exception& e) {
        CopyError(error_msg, error_msg_maxsize, e);
        return PROVER_ERROR;

    } catch (...) {
        CopyErrorFmt(error_msg, error_msg_maxsize, "unknown error");
        return PROVER_ERROR;
    }

    return PROVER_OK;
}

void
groth16_proof_size(
    unsigned long long *proof_size)
{
    *proof_size = ProofBufferMinSize();
}

int
groth16_prover_create(
    void                **prover_object,
    const void          *zkey_buffer,
    unsigned long long   zkey_size,
    char                *error_msg,
    unsigned long long   error_msg_maxsize)
{
    try {
        if (prover_object == NULL) {
            throw std::invalid_argument("Null prover object");
        }

        if (zkey_buffer == NULL) {
            throw std::invalid_argument("Null zkey buffer");
        }

        Groth16Prover *prover = new Groth16Prover(zkey_buffer, zkey_size);

        *prover_object = prover;

    } catch (std::exception& e) {
        CopyError(error_msg, error_msg_maxsize, e);
        return PROVER_ERROR;

    } catch (std::exception *e) {
        CopyError(error_msg, error_msg_maxsize, *e);
        delete e;
        return PROVER_ERROR;

    } catch (...) {
        CopyErrorFmt(error_msg, error_msg_maxsize, "unknown error");
        return PROVER_ERROR;
    }

    return PROVER_OK;
}

int
groth16_prover_create_zkey_file(
    void                **prover_object,
    const char          *zkey_file_path,
    char                *error_msg,
    unsigned long long   error_msg_maxsize)
{
    try {
        if (prover_object == NULL) {
            throw std::invalid_argument("Null prover object");
        }

        if (zkey_file_path == NULL) {
            throw std::invalid_argument("Null zkey file path");
        }

        // The prover keeps the file mapped: it reads the zkey in place.
        *prover_object = new Groth16Prover(std::string(zkey_file_path));

    } catch (std::exception& e) {
        CopyError(error_msg, error_msg_maxsize, e);
        return PROVER_ERROR;

    } catch (std::exception *e) {
        CopyError(error_msg, error_msg_maxsize, *e);
        delete e;
        return PROVER_ERROR;

    } catch (...) {
        CopyErrorFmt(error_msg, error_msg_maxsize, "unknown error");
        return PROVER_ERROR;
    }

    return PROVER_OK;
}

int
groth16_prover_prove(
    void                *prover_object,
    const void          *wtns_buffer,
    unsigned long long   wtns_size,
    char                *proof_buffer,
    unsigned long long  *proof_size,
    char                *public_buffer,
    unsigned long long  *public_size,
    char                *error_msg,
    unsigned long long   error_msg_maxsize)
{
    if (!prover_object) {
        CopyErrorFmt(error_msg, error_msg_maxsize, "Null prover object");
        return PROVER_ERROR;
    }

    if (!wtns_buffer) {
        CopyErrorFmt(error_msg, error_msg_maxsize, "Null witness buffer");
        return PROVER_ERROR;
    }

    if (!proof_buffer) {
        CopyErrorFmt(error_msg, error_msg_maxsize, "Null proof buffer");
        return PROVER_ERROR;
    }

    if (!proof_size) {
        CopyErrorFmt(error_msg, error_msg_maxsize, "Null proof size");
        return PROVER_ERROR;
    }

    if (!public_buffer) {
        CopyErrorFmt(error_msg, error_msg_maxsize, "Null public buffer");
        return PROVER_ERROR;
    }

    if (!public_size) {
        CopyErrorFmt(error_msg, error_msg_maxsize, "Null public size");
        return PROVER_ERROR;
    }

    auto prover = static_cast<Groth16Prover*>(prover_object);

    std::string stringProof;
    std::string stringPublic;

    try {
        prover->prove(wtns_buffer, wtns_size, stringProof, stringPublic);

    } catch(InvalidWitnessLengthException& e) {
        CopyError(error_msg, error_msg_maxsize, e);
        return PROVER_INVALID_WITNESS_LENGTH;

    } catch (std::exception& e) {
        CopyError(error_msg, error_msg_maxsize, e);
        return PROVER_ERROR;

    } catch (std::exception *e) {
        CopyError(error_msg, error_msg_maxsize, *e);
        delete e;
        return PROVER_ERROR;

    } catch (...) {
        CopyErrorFmt(error_msg, error_msg_maxsize, "unknown error");
        return PROVER_ERROR;
    }

    // Check for overflow before adding 1 for null terminator
    if (stringProof.length() >= ULLONG_MAX || stringPublic.length() >= ULLONG_MAX) {
        CopyErrorFmt(error_msg, error_msg_maxsize, "Proof or public data too large");
        return PROVER_ERROR;
    }

    unsigned long long requiredProofSize = stringProof.length() + 1;
    unsigned long long requiredPublicSize = stringPublic.length() + 1;

    if (*proof_size < requiredProofSize || *public_size < requiredPublicSize) {
        unsigned long long origProofSize = *proof_size;
        unsigned long long origPublicSize = *public_size;
        *proof_size = requiredProofSize;
        *public_size = requiredPublicSize;

        CopyErrorFmt(error_msg, error_msg_maxsize,
            "Buffer insufficient for generated proof. Required - proof: %llu (provided: %llu), public: %llu (provided: %llu)",
            requiredProofSize, origProofSize, requiredPublicSize, origPublicSize);
        return PROVER_ERROR_SHORT_BUFFER;
    }

    std::memcpy(proof_buffer, stringProof.c_str(), stringProof.length());
    proof_buffer[stringProof.length()] = '\0';
    *proof_size = stringProof.length();

    std::memcpy(public_buffer, stringPublic.c_str(), stringPublic.length());
    public_buffer[stringPublic.length()] = '\0';
    *public_size = stringPublic.length();

    return PROVER_OK;
}

void
groth16_prover_destroy(void *prover_object)
{
    if (prover_object != NULL) {
        Groth16Prover *prover = static_cast<Groth16Prover*>(prover_object);

        delete prover;
    }
}

int
groth16_prover(
    const void          *zkey_buffer,
    unsigned long long   zkey_size,
    const void          *wtns_buffer,
    unsigned long long   wtns_size,
    char                *proof_buffer,
    unsigned long long  *proof_size,
    char                *public_buffer,
    unsigned long long  *public_size,
    char                *error_msg,
    unsigned long long   error_msg_maxsize)
{
    void *prover = NULL;

    int error = groth16_prover_create(
                    &prover,
                    zkey_buffer,
                    zkey_size,
                    error_msg,
                    error_msg_maxsize);

    if (error != PROVER_OK) {
        return error;
    }

    error = groth16_prover_prove(
                    prover,
                    wtns_buffer,
                    wtns_size,
                    proof_buffer,
                    proof_size,
                    public_buffer,
                    public_size,
                    error_msg,
                    error_msg_maxsize);

    groth16_prover_destroy(prover);

    return error;
}

int
groth16_prover_zkey_file(
    const char          *zkey_file_path,
    const void          *wtns_buffer,
    unsigned long long   wtns_size,
    char                *proof_buffer,
    unsigned long long  *proof_size,
    char                *public_buffer,
    unsigned long long  *public_size,
    char                *error_msg,
    unsigned long long   error_msg_maxsize)
{
    BinFileUtils::FileLoader fileLoader;

    try {
        fileLoader.load(zkey_file_path);

    } catch (std::exception& e) {
        CopyError(error_msg, error_msg_maxsize, e);
        return PROVER_ERROR;
    }

    return groth16_prover(
            fileLoader.dataBuffer(),
            fileLoader.dataSize(),
            wtns_buffer,
            wtns_size,
            proof_buffer,
            proof_size,
            public_buffer,
            public_size,
            error_msg,
            error_msg_maxsize);
}
