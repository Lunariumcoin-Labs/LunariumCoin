// Copyright (c) 2017-2019 The PIVX developers
// Copyright (c) 2021-2022 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef PIVX_BLOCKSIGNATURE_H
#define PIVX_BLOCKSIGNATURE_H

#include "key.h"
#include "primitives/block.h"
#include "keystore.h"

bool SignBlockWithKey(CBlock& block, const CKey& key);
bool SignBlock(CBlock& block, const CKeyStore& keystore);

/**
 * v5.5 post-quantum block signature, used when the coinstake pays back to an
 * OP_PQCHECK output (spec section 5):
 *   vchBlockSig = alg(1) || len(1) || ECDSA DER signature (len bytes) || post-quantum signature
 * Both halves sign the block hash; the post-quantum one with context PQ_BLOCK_CONTEXT.
 */
extern const std::string PQ_BLOCK_CONTEXT;
bool SignBlockPQ(CBlock& block, unsigned char alg, const CKey& keyEcdsa, const std::vector<unsigned char>& skPQ);
class CPQKey;
bool SignBlockWithPQKey(CBlock& block, const CPQKey& key);

/**
 * enableP2PKH: P2PKH coinstakes allowed (UPGRADE_P2PKH_BLOCK_SIGNATURES).
 * enablePQ:    post-quantum coinstakes allowed (UPGRADE_V55_PQ).
 * requirePQ:   only post-quantum coinstakes allowed (UPGRADE_V55_PQ_STRICT).
 */
bool CheckBlockSignature(const CBlock& block, const bool enableP2PKH, const bool enablePQ = false, const bool requirePQ = false);

#endif //PIVX_BLOCKSIGNATURE_H
