#include <stdexcept>

#include "zkey_utils.hpp"

namespace ZKeyUtils {


Header::Header() {
    mpz_init(qPrime);
    mpz_init(rPrime);
}

Header::~Header() {
    mpz_clear(qPrime);
    mpz_clear(rPrime);
}


std::unique_ptr<Header> loadHeader(BinFileUtils::BinFile *f) {

    std::unique_ptr<Header> h(new Header());

    f->startReadSection(1);
    uint32_t protocol = f->readU32LE();
    if (protocol != 1) {
        throw std::invalid_argument( "zkey file is not groth16" );
    }
    f->endReadSection();

    f->startReadSection(2);

    h->n8q = f->readU32LE();
    mpz_import(h->qPrime, h->n8q, -1, 1, -1, 0, f->read(h->n8q));

    h->n8r = f->readU32LE();
    mpz_import(h->rPrime, h->n8r , -1, 1, -1, 0, f->read(h->n8r));

    h->nVars = f->readU32LE();
    h->nPublic = f->readU32LE();
    h->domainSize = f->readU32LE();

    // 64-bit sizes, so a huge n8q can't wrap them around.
    const u_int64_t n8q = h->n8q;
    h->vk_alpha1 = f->read(n8q*2);
    h->vk_beta1 = f->read(n8q*2);
    h->vk_beta2 = f->read(n8q*4);
    h->vk_gamma2 = f->read(n8q*4);
    h->vk_delta1 = f->read(n8q*2);
    h->vk_delta2 = f->read(n8q*4);
    f->endReadSection();

    h->nCoefs = f->getSectionSize(4) / (12 + (u_int64_t)h->n8r);

    return h;
}

} // namespace

