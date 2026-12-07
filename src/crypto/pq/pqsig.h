// Copyright (c) 2026 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef LUNARIUM_CRYPTO_PQ_PQSIG_H
#define LUNARIUM_CRYPTO_PQ_PQSIG_H

/**
 * Post-quantum signature primitives used by the v5.5 upgrade.
 *
 *  - ML-DSA-44 (FIPS 204), PQClean "clean" implementation (crypto/pq/mldsa44).
 *  - SLH-DSA-SHA2-128s (FIPS 205), slhdsa-c implementation (crypto/pq/slhdsa).
 *
 * Both are used through the FIPS "pure" interface with a context string, so a
 * signature made for one purpose (transaction input, block, spork...) can never
 * be replayed as a signature for another purpose.
 *
 * Vendored upstream versions:
 *  - PQClean  0586a824fc0d49df0b6b6e9179d8d15d06d0974f
 *  - slhdsa-c 4d41884ab277ad7511fdc54123744a565b79b9a1
 */

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace pqsig {

// ---- ML-DSA-44 -------------------------------------------------------------
static const size_t MLDSA44_PUBKEY_SIZE = 1312;
static const size_t MLDSA44_SECKEY_SIZE = 2560;
static const size_t MLDSA44_SIG_SIZE = 2420;
static const size_t MLDSA44_SEED_SIZE = 32;

/** Deterministic key generation from a 32-byte seed (FIPS 204 KeyGen_internal(xi)). */
bool MLDSA44_KeyFromSeed(const unsigned char* seed32, std::vector<unsigned char>& pk, std::vector<unsigned char>& sk);
/** Hedged signature (fresh randomness from the node's strong RNG). */
bool MLDSA44_Sign(const std::vector<unsigned char>& sk, const unsigned char* msg, size_t msglen,
                  const std::string& ctx, std::vector<unsigned char>& sig);
bool MLDSA44_Verify(const std::vector<unsigned char>& pk, const unsigned char* msg, size_t msglen,
                    const std::string& ctx, const std::vector<unsigned char>& sig);

// ---- SLH-DSA-SHA2-128s -----------------------------------------------------
static const size_t SLHDSA128S_PUBKEY_SIZE = 32;
static const size_t SLHDSA128S_SECKEY_SIZE = 64;
static const size_t SLHDSA128S_SIG_SIZE = 7856;
static const size_t SLHDSA128S_SEED_SIZE = 48; // SK.seed || SK.prf || PK.seed

/** Deterministic key generation from a 48-byte seed (FIPS 205 slh_keygen_internal). */
bool SLHDSA128s_KeyFromSeed(const unsigned char* seed48, std::vector<unsigned char>& pk, std::vector<unsigned char>& sk);
/** Hedged signature (fresh randomness from the node's strong RNG). */
bool SLHDSA128s_Sign(const std::vector<unsigned char>& sk, const unsigned char* msg, size_t msglen,
                     const std::string& ctx, std::vector<unsigned char>& sig);
bool SLHDSA128s_Verify(const std::vector<unsigned char>& pk, const unsigned char* msg, size_t msglen,
                       const std::string& ctx, const std::vector<unsigned char>& sig);

/** Known-answer self test of both algorithms; run once at startup. */
bool SelfTest();

} // namespace pqsig

#endif // LUNARIUM_CRYPTO_PQ_PQSIG_H
