/**
 * Checks that the verifier only accepts public inputs in canonical form.
 *
 * Run it as
 * ./test_public_input <verification_key_file>
 * Return 0 if every check passes.
 */

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

#include "public_input.hpp"
#include "verifier.h"

namespace {

// A proof made from testdata/, and its public input.
const char PROOF[] =
    "{\"pi_a\":[\"5966724720962406891203964769418411306399542810184245432864555866620890029998\","
    "\"12791498785268852883824103365021950377511984326877206591619197650587253600833\",\"1\"],"
    "\"pi_b\":[[\"5048085556352098561053816076673709680299815663766621451726256288001882617066\","
    "\"2803188516745154518028180605968840821195648758386127448575273697358949363324\"],"
    "[\"12173734197082791834743470301083733779605858142121862097789343744379595477087\","
    "\"8912220148557774609188025181076791711036660353646475483749465741351751792977\"],[\"1\",\"0\"]],"
    "\"pi_c\":[\"3860613449511599337449728900272998476807888319677091220523913306827825060133\","
    "\"7252386454383513595602288314240687400543573790937496510824183054054924134270\",\"1\"],"
    "\"protocol\":\"groth16\"}";

const char INPUT[]        = "7713112592372404476342535432037683616424591277138491596200192981572885523208";
const char INPUT_PLUS_1[] = "7713112592372404476342535432037683616424591277138491596200192981572885523209";
const char INPUT_PLUS_R[] = "29601355464211679698588941177294958704972955677554525939898397168148694018825";

const char R[]         = "21888242871839275222246405745257275088548364400416034343698204186575808495617";
const char R_MINUS_1[] = "21888242871839275222246405745257275088548364400416034343698204186575808495616";

int failures = 0;

void check(bool ok, const std::string &what)
{
    std::printf("%s %s\n", ok ? "ok    " : "FAILED", what.c_str());

    if (!ok) {
        failures++;
    }
}

std::string readFile(const char *path)
{
    std::ifstream file(path, std::ios::binary);

    if (!file) {
        throw std::runtime_error(std::string("Can't open ") + path);
    }

    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

bool isRejected(const std::string &input)
{
    try {
        parsePublicInput(input);
    } catch (const std::invalid_argument &) {
        return true;
    }

    return false;
}

int verify(const std::string &input, const std::string &verificationKey)
{
    const std::string inputs = "[\"" + input + "\"]";
    char error[256] = {0};

    return groth16_verify(PROOF, inputs.c_str(), verificationKey.c_str(), error, sizeof error);
}

void testParsePublicInput()
{
    check(AltBn128::Fr.eq(parsePublicInput("0"), AltBn128::Fr.zero()), "0 is parsed as zero");
    check(AltBn128::Fr.eq(parsePublicInput("1"), AltBn128::Fr.one()), "1 is parsed as one");
    check(AltBn128::Fr.eq(parsePublicInput(R_MINUS_1), AltBn128::Fr.negOne()), "r - 1 is parsed as minus one");

    check(isRejected(R), "r is rejected");
    check(isRejected(INPUT_PLUS_R), "a value above r is rejected");
    check(isRejected("-1"), "a negative number is rejected");
    check(isRejected("01"), "a leading zero is rejected");
    check(isRejected("+1"), "a plus sign is rejected");
    check(isRejected(" 1"), "a leading space is rejected");
    check(isRejected("1 "), "a trailing space is rejected");
    check(isRejected("0x1"), "a hexadecimal number is rejected");
    check(isRejected("abc"), "text is rejected");
    check(isRejected(""), "an empty string is rejected");
    check(isRejected(std::string("1\0002", 3)), "an embedded NUL is rejected");
}

void testVerify(const std::string &verificationKey)
{
    check(verify(INPUT, verificationKey) == VERIFIER_VALID_PROOF, "the proof verifies with its public input");
    check(verify(INPUT_PLUS_1, verificationKey) == VERIFIER_INVALID_PROOF, "the proof is invalid for another input");
    check(verify(INPUT_PLUS_R, verificationKey) == VERIFIER_ERROR, "the public input plus r is an error");
}

} // namespace

int
main(int argc, char **argv)
{
    if (argc != 2) {
        std::fprintf(stderr, "Usage: %s <verification_key_file>\n", argv[0]);
        return 1;
    }

    try {
        testParsePublicInput();
        testVerify(readFile(argv[1]));

    } catch (const std::exception &e) {
        std::printf("FAILED %s\n", e.what());
        return 1;
    }

    std::printf("%d checks failed\n", failures);

    return failures == 0 ? 0 : 1;
}
