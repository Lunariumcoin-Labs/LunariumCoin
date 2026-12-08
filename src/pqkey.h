// Copyright (c) 2026 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef LUNARIUM_PQKEY_H
#define LUNARIUM_PQKEY_H

/**
 * v5.5 wallet keys for post-quantum (hybrid) addresses.
 *
 * Every post-quantum address is controlled by ONE 32-byte secret seed. Both halves
 * of the hybrid key are derived from it, so backing up the seed backs up the address:
 *
 *   ECDSA secret   = SHA256("XLN-PQ-v1/key/ecdsa"  || alg || seed)
 *   ML-DSA-44 xi   = SHA256("XLN-PQ-v1/key/mldsa"  || seed)            (alg 1)
 *   SLH-DSA seed48 = SHA512("XLN-PQ-v1/key/slhdsa" || seed)[0..48]      (alg 2)
 *
 * Text forms (Base58Check, 53 characters): address "Lq..." = alg + keyhash, secret "Sq..." = alg + seed.
 *
 * The address commits to both public keys: keyhash = PQKeyHash(alg, pk_ecdsa, pk_pq).
 */

#include "allocators.h"
#include "key.h"
#include "pubkey.h"
#include "serialize.h"
#include "uint256.h"

#include <string>
#include <vector>

class CScript;
struct PQScriptSig;

typedef std::vector<unsigned char, secure_allocator<unsigned char> > CPQSeed;

static const size_t PQ_KEY_SEED_SIZE = 32;

/** Public half of a hybrid post-quantum key. */
class CPQPubKey
{
public:
    unsigned char alg{0};
    CPubKey pkEcdsa;
    std::vector<unsigned char> pkPQ;

    bool IsValid() const;
    uint256 GetKeyHash() const;
    /** OP_PQCHECK <alg> <keyhash> */
    CScript GetScript() const;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action)
    {
        READWRITE(alg);
        READWRITE(pkEcdsa);
        READWRITE(pkPQ);
    }

    friend bool operator==(const CPQPubKey& a, const CPQPubKey& b)
    {
        return a.alg == b.alg && a.pkEcdsa == b.pkEcdsa && a.pkPQ == b.pkPQ;
    }
};

/** Private hybrid post-quantum key (seed plus the derived key pair). */
class CPQKey
{
    unsigned char alg{0};
    CPQSeed seed;
    CKey keyEcdsa;
    std::vector<unsigned char> skPQ;
    CPQPubKey pub;
    bool fValid{false};

public:
    CPQKey() {}
    ~CPQKey();
    CPQKey(const CPQKey& other);
    CPQKey& operator=(const CPQKey& other);

    /** Derive the whole key from alg and a 32-byte seed. */
    bool Set(unsigned char algIn, const unsigned char* seed32);
    /** Fresh key from the node's strong RNG. */
    bool MakeNew(unsigned char algIn);

    bool IsValid() const { return fValid; }
    unsigned char GetAlg() const { return alg; }
    const CPQSeed& GetSeed() const { return seed; }
    const CPQPubKey& GetPubKey() const { return pub; }
    uint256 GetKeyHash() const { return pub.GetKeyHash(); }
    const CKey& GetEcdsaKey() const { return keyEcdsa; }
    /** Post-quantum secret key (for signers that take the raw key, such as masternode announcements). */
    const std::vector<unsigned char>& GetPQSecretKey() const { return skPQ; }

    /** Hybrid transaction signature over sighash; both signatures end with nHashType. */
    bool SignTx(const uint256& sighash, int nHashType, PQScriptSig& out) const;
    /** Post-quantum signature of a 32-byte hash under the given FIPS context string. */
    bool SignPQ(const uint256& hash, const std::string& ctx, std::vector<unsigned char>& sigOut) const;
};

/** Base58Check of prefix || version || data (helpers for post-quantum addresses and secrets). */
std::string EncodePQData(const std::vector<unsigned char>& prefix, unsigned char version, const unsigned char* data, size_t len);
bool DecodePQData(const std::string& str, const std::vector<unsigned char>& prefix, unsigned char& version, std::vector<unsigned char>& data, size_t len);

/** FIPS context of post-quantum signed messages (signmessagepq). */
extern const std::string PQ_MSG_CONTEXT;
/** Signed-message blob: version(1) | CPQPubKey | ECDSA DER signature | PQ signature, all over msgHash. */
bool SignPQMessageHash(const CPQKey& key, const uint256& msgHash, std::vector<unsigned char>& out);
/** True when blob is a valid signature of msgHash by the key with this alg and keyhash. */
bool VerifyPQMessageHash(unsigned char alg, const uint256& keyhash, const uint256& msgHash, const std::vector<unsigned char>& blob);

/** Text form of a post-quantum secret: Base58Check "Sq..." (mainnet), data = alg + seed. */
std::string EncodePQSecret(const CPQKey& key);
bool DecodePQSecret(const std::string& str, CPQKey& keyOut);

#endif // LUNARIUM_PQKEY_H
