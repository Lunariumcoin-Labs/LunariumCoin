// Copyright (c) 2026 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Verification only: no randomness needed, so this file is also built into
// libbitcoinconsensus. Key generation and signing live in pqsig_sign.cpp.

#include "crypto/pq/pqsig.h"

extern "C" {
#include "crypto/pq/mldsa44/api.h"
#include "crypto/pq/slhdsa/slh_dsa.h"
}

namespace pqsig {

bool MLDSA44_Verify(const std::vector<unsigned char>& pk, const unsigned char* msg, size_t msglen,
                    const std::string& ctx, const std::vector<unsigned char>& sig)
{
    if (pk.size() != MLDSA44_PUBKEY_SIZE || sig.size() != MLDSA44_SIG_SIZE || ctx.size() > 255) return false;
    return PQCLEAN_MLDSA44_CLEAN_crypto_sign_verify_ctx(sig.data(), sig.size(), msg, msglen,
            (const uint8_t*)ctx.data(), ctx.size(), pk.data()) == 0;
}

bool SLHDSA128s_Verify(const std::vector<unsigned char>& pk, const unsigned char* msg, size_t msglen,
                       const std::string& ctx, const std::vector<unsigned char>& sig)
{
    if (pk.size() != SLHDSA128S_PUBKEY_SIZE || sig.size() != SLHDSA128S_SIG_SIZE || ctx.size() > 255) return false;
    return slh_verify(msg, msglen, sig.data(), sig.size(), (const uint8_t*)ctx.data(), ctx.size(),
                      pk.data(), &slh_dsa_sha2_128s) == 1;
}

} // namespace pqsig
