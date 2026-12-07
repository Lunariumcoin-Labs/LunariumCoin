// Copyright (c) 2026 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "crypto/pq/pqsig.h"

#include "random.h"
#include "support/cleanse.h"

#include <cstring>

extern "C" {
#include "crypto/pq/mldsa44/api.h"
#include "crypto/pq/slhdsa/slh_dsa.h"
}

namespace {

/**
 * PQClean draws all of its randomness through randombytes(). For deterministic
 * key generation the caller installs a seed here; it is consumed exactly once
 * and then cleared. Every other request (the hedging randomness of a
 * signature) is served by the node's strong RNG.
 */
thread_local const unsigned char* g_seed = nullptr;
thread_local size_t g_seed_len = 0;

int StrongRng(uint8_t* out, size_t len)
{
    while (len > 0) {
        const int chunk = len > 32 ? 32 : (int)len;
        GetStrongRandBytes(out, chunk);
        out += chunk;
        len -= chunk;
    }
    return 0;
}

bool CheckCtx(const std::string& ctx) { return ctx.size() <= 255; }

} // namespace

extern "C" int PQCLEAN_randombytes(uint8_t* output, size_t n)
{
    if (g_seed) {
        if (n != g_seed_len) return -1; // never stretch or truncate a seed
        memcpy(output, g_seed, n);
        g_seed = nullptr;
        g_seed_len = 0;
        return 0;
    }
    return StrongRng(output, n);
}

namespace pqsig {

// ---- ML-DSA-44 -------------------------------------------------------------

bool MLDSA44_KeyFromSeed(const unsigned char* seed32, std::vector<unsigned char>& pk, std::vector<unsigned char>& sk)
{
    pk.assign(MLDSA44_PUBKEY_SIZE, 0);
    sk.assign(MLDSA44_SECKEY_SIZE, 0);
    g_seed = seed32;
    g_seed_len = MLDSA44_SEED_SIZE;
    const int r = PQCLEAN_MLDSA44_CLEAN_crypto_sign_keypair(pk.data(), sk.data());
    const bool consumed = (g_seed == nullptr);
    g_seed = nullptr;
    g_seed_len = 0;
    if (r != 0 || !consumed) {
        memory_cleanse(sk.data(), sk.size());
        pk.clear();
        sk.clear();
        return false;
    }
    return true;
}

bool MLDSA44_Sign(const std::vector<unsigned char>& sk, const unsigned char* msg, size_t msglen,
                  const std::string& ctx, std::vector<unsigned char>& sig)
{
    if (sk.size() != MLDSA44_SECKEY_SIZE || !CheckCtx(ctx)) return false;
    sig.assign(MLDSA44_SIG_SIZE, 0);
    size_t siglen = 0;
    const int r = PQCLEAN_MLDSA44_CLEAN_crypto_sign_signature_ctx(sig.data(), &siglen, msg, msglen,
            (const uint8_t*)ctx.data(), ctx.size(), sk.data());
    if (r != 0 || siglen != MLDSA44_SIG_SIZE) {
        sig.clear();
        return false;
    }
    return true;
}

bool MLDSA44_Verify(const std::vector<unsigned char>& pk, const unsigned char* msg, size_t msglen,
                    const std::string& ctx, const std::vector<unsigned char>& sig)
{
    if (pk.size() != MLDSA44_PUBKEY_SIZE || sig.size() != MLDSA44_SIG_SIZE || !CheckCtx(ctx)) return false;
    return PQCLEAN_MLDSA44_CLEAN_crypto_sign_verify_ctx(sig.data(), sig.size(), msg, msglen,
            (const uint8_t*)ctx.data(), ctx.size(), pk.data()) == 0;
}

// ---- SLH-DSA-SHA2-128s -----------------------------------------------------

bool SLHDSA128s_KeyFromSeed(const unsigned char* seed48, std::vector<unsigned char>& pk, std::vector<unsigned char>& sk)
{
    pk.assign(SLHDSA128S_PUBKEY_SIZE, 0);
    sk.assign(SLHDSA128S_SECKEY_SIZE, 0);
    // FIPS 205: SK.seed, SK.prf, PK.seed, each n = 16 bytes.
    if (slh_keygen_internal(sk.data(), pk.data(), seed48, seed48 + 16, seed48 + 32, &slh_dsa_sha2_128s) != 0) {
        memory_cleanse(sk.data(), sk.size());
        pk.clear();
        sk.clear();
        return false;
    }
    return true;
}

bool SLHDSA128s_Sign(const std::vector<unsigned char>& sk, const unsigned char* msg, size_t msglen,
                     const std::string& ctx, std::vector<unsigned char>& sig)
{
    if (sk.size() != SLHDSA128S_SECKEY_SIZE || !CheckCtx(ctx)) return false;
    unsigned char addrnd[16];
    StrongRng(addrnd, sizeof(addrnd));
    sig.assign(SLHDSA128S_SIG_SIZE, 0);
    const size_t n = slh_sign(sig.data(), msg, msglen, (const uint8_t*)ctx.data(), ctx.size(),
                              sk.data(), addrnd, &slh_dsa_sha2_128s);
    if (n != SLHDSA128S_SIG_SIZE) {
        sig.clear();
        return false;
    }
    return true;
}

bool SLHDSA128s_Verify(const std::vector<unsigned char>& pk, const unsigned char* msg, size_t msglen,
                       const std::string& ctx, const std::vector<unsigned char>& sig)
{
    if (pk.size() != SLHDSA128S_PUBKEY_SIZE || sig.size() != SLHDSA128S_SIG_SIZE || !CheckCtx(ctx)) return false;
    return slh_verify(msg, msglen, sig.data(), sig.size(), (const uint8_t*)ctx.data(), ctx.size(),
                      pk.data(), &slh_dsa_sha2_128s) == 1;
}

// ---- Self test --------------------------------------------------------------

bool SelfTest()
{
    static const unsigned char msg[] = "LunariumCoin v5.5 post-quantum self test";
    unsigned char seed[48];
    for (unsigned i = 0; i < sizeof(seed); i++) seed[i] = (unsigned char)i;

    std::vector<unsigned char> pk, sk, sig, pk2, sk2;

    // ML-DSA-44: deterministic keys, sign/verify round trip, tamper rejection.
    if (!MLDSA44_KeyFromSeed(seed, pk, sk)) return false;
    if (!MLDSA44_KeyFromSeed(seed, pk2, sk2) || pk != pk2 || sk != sk2) return false;
    if (!MLDSA44_Sign(sk, msg, sizeof(msg), "selftest", sig)) return false;
    if (!MLDSA44_Verify(pk, msg, sizeof(msg), "selftest", sig)) return false;
    if (MLDSA44_Verify(pk, msg, sizeof(msg), "selftesT", sig)) return false;
    sig[17] ^= 1;
    if (MLDSA44_Verify(pk, msg, sizeof(msg), "selftest", sig)) return false;

    // SLH-DSA-SHA2-128s: same checks.
    if (!SLHDSA128s_KeyFromSeed(seed, pk, sk)) return false;
    if (!SLHDSA128s_KeyFromSeed(seed, pk2, sk2) || pk != pk2 || sk != sk2) return false;
    if (!SLHDSA128s_Sign(sk, msg, sizeof(msg), "selftest", sig)) return false;
    if (!SLHDSA128s_Verify(pk, msg, sizeof(msg), "selftest", sig)) return false;
    if (SLHDSA128s_Verify(pk, msg, sizeof(msg), "selftesT", sig)) return false;
    sig[17] ^= 1;
    if (SLHDSA128s_Verify(pk, msg, sizeof(msg), "selftest", sig)) return false;

    memory_cleanse(sk.data(), sk.size());
    memory_cleanse(sk2.data(), sk2.size());
    return true;
}

} // namespace pqsig
