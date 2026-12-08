// Copyright (c) 2026 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef LUNARIUM_SCRIPT_PQ_H
#define LUNARIUM_SCRIPT_PQ_H

/**
 * v5.5 post-quantum outputs (spec section 3).
 *
 *   scriptPubKey:  OP_PQCHECK <OP_alg> <32-byte keyhash>           (35 bytes)
 *   scriptSig:     <sig_ecdsa> <pk_ecdsa> <sig_pq> <pk_pq>          (exactly these 4 pushes, canonical encoding)
 *
 *   keyhash = SHA256d( alg || pk_ecdsa(33, compressed) || pk_pq )
 *
 * Both signatures commit to the same legacy sighash with the same hash type
 * (the last byte of each signature). The post-quantum signature uses the FIPS
 * context string PQ_TX_CONTEXT, so it cannot be replayed in another protocol.
 *
 * These outputs are validated natively (VerifyPQInput) instead of by the generic
 * script interpreter, because the post-quantum keys and signatures are larger
 * than MAX_SCRIPT_ELEMENT_SIZE. The rule applies only with SCRIPT_VERIFY_PQ,
 * which is set from the UPGRADE_V55_PQ height.
 */

#include "script/script.h"
#include "uint256.h"

#include <string>
#include <vector>

enum PQAlgorithm : unsigned char {
    PQ_ALG_MLDSA44 = 0x01,    //!< ECDSA secp256k1 + ML-DSA-44 (standard address)
    PQ_ALG_SLHDSA128S = 0x02, //!< ECDSA secp256k1 + SLH-DSA-SHA2-128s (vault address)
};

/** FIPS context string of every post-quantum transaction input signature. */
extern const std::string PQ_TX_CONTEXT;

static const unsigned int PQ_ECDSA_PUBKEY_SIZE = 33;

/** True for an algorithm that outputs may use. Unknown algorithms make an output unspendable. */
bool IsKnownPQAlgorithm(unsigned char alg);
/** Exact post-quantum public key size for alg, or 0 if unknown. */
size_t PQPubKeySize(unsigned char alg);
/** Exact post-quantum signature size for alg (without the hash type byte), or 0 if unknown. */
size_t PQSigSize(unsigned char alg);

uint256 PQKeyHash(unsigned char alg, const std::vector<unsigned char>& pkEcdsa, const std::vector<unsigned char>& pkPQ);

/** Build OP_PQCHECK <alg> <keyhash>. */
CScript GetScriptForPQ(unsigned char alg, const uint256& keyhash);
/** Parse OP_PQCHECK <alg> <keyhash>; true only for the exact 35-byte template. */
bool MatchPayToPQ(const CScript& script, unsigned char& alg, uint256& keyhash);

/**
 * v5.5 post-quantum cold staking (spec section 6b).
 *
 *   OP_PQCOLDSTAKE <OP_alg_staker> <32B staker keyhash> <OP_alg_owner> <32B owner keyhash>   (69 bytes)
 *
 * Spent with the same 4-push scriptSig as OP_PQCHECK. The owner key spends freely.
 * The staker key spends only inside a coinstake whose outputs, except the marker
 * and an optional last (masternode) output, all pay back to this same script;
 * ConnectBlock bounds that last output and the restaked amount.
 */
struct PQColdStakeKeys {
    unsigned char algStaker;
    uint256 hashStaker;
    unsigned char algOwner;
    uint256 hashOwner;
};

CScript GetScriptForPQColdStake(const PQColdStakeKeys& keys);
/** Parse the exact 69-byte OP_PQCOLDSTAKE template. */
bool MatchPayToPQColdStake(const CScript& script, PQColdStakeKeys& keys);

struct PQScriptSig {
    std::vector<unsigned char> sigEcdsa; //!< DER signature + hash type byte
    std::vector<unsigned char> pkEcdsa;  //!< 33-byte compressed public key
    std::vector<unsigned char> sigPQ;    //!< post-quantum signature + hash type byte
    std::vector<unsigned char> pkPQ;     //!< post-quantum public key
};

CScript BuildPQScriptSig(const PQScriptSig& in);
/** Parse a scriptSig; true only when it is exactly the 4 canonically encoded pushes. */
bool ParsePQScriptSig(const CScript& scriptSig, PQScriptSig& out);

#endif // LUNARIUM_SCRIPT_PQ_H
