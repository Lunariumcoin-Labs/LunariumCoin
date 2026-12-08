// Copyright (c) 2017-2020 The PIVX developers
// Copyright (c) 2021-2022 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "blocksignature.h"
#include "main.h"
#include "crypto/pq/pqsig.h"
#include "script/pq.h"
#include "script/standard.h"
#include "pqkey.h"

const std::string PQ_BLOCK_CONTEXT = "XLN-PQ-v1/block";

bool SignBlockPQ(CBlock& block, unsigned char alg, const CKey& keyEcdsa, const std::vector<unsigned char>& skPQ)
{
    const uint256 hash = block.GetHash();
    std::vector<unsigned char> sigEcdsa, sigPQ;
    if (!keyEcdsa.Sign(hash, sigEcdsa) || sigEcdsa.size() > 0xff)
        return error("%s: ECDSA signing failed", __func__);
    bool fSigned = false;
    if (alg == PQ_ALG_MLDSA44)
        fSigned = pqsig::MLDSA44_Sign(skPQ, hash.begin(), hash.size(), PQ_BLOCK_CONTEXT, sigPQ);
    else if (alg == PQ_ALG_SLHDSA128S)
        fSigned = pqsig::SLHDSA128s_Sign(skPQ, hash.begin(), hash.size(), PQ_BLOCK_CONTEXT, sigPQ);
    if (!fSigned)
        return error("%s: post-quantum signing failed", __func__);
    block.vchBlockSig.clear();
    block.vchBlockSig.push_back(alg);
    block.vchBlockSig.push_back((unsigned char)sigEcdsa.size());
    block.vchBlockSig.insert(block.vchBlockSig.end(), sigEcdsa.begin(), sigEcdsa.end());
    block.vchBlockSig.insert(block.vchBlockSig.end(), sigPQ.begin(), sigPQ.end());
    return true;
}

/** Verify the hybrid signature of a block whose coinstake pays back to an OP_PQCHECK output. */
static bool CheckPQBlockSignature(const CBlock& block, const std::vector<valtype>& vSolutions)
{
    // The output the coinstake pays back to: OP_PQCHECK <alg> <keyhash>, or
    // OP_PQCOLDSTAKE <alg> <staker hash> <alg> <owner hash> (either key may sign).
    if ((vSolutions.size() != 2 && vSolutions.size() != 4) || vSolutions[0].size() != 1 || vSolutions[1].size() != 32 ||
        (vSolutions.size() == 4 && (vSolutions[2].size() != 1 || vSolutions[3].size() != 32)))
        return error("%s: malformed post-quantum stake output", __func__);

    // The staker's keys come from the coinstake input, and must be one of that output's keys.
    PQScriptSig in;
    if (!ParsePQScriptSig(block.vtx[1].vin[0].scriptSig, in) || in.pkEcdsa.size() != PQ_ECDSA_PUBKEY_SIZE)
        return error("%s: coinstake input is not a post-quantum input", __func__);
    unsigned char alg = 0;
    for (size_t k = 0; k + 1 < vSolutions.size(); k += 2) {
        const unsigned char a = vSolutions[k][0];
        if (!IsKnownPQAlgorithm(a))
            return error("%s: unknown post-quantum algorithm %d", __func__, a);
        uint256 keyhash;
        std::copy(vSolutions[k + 1].begin(), vSolutions[k + 1].end(), keyhash.begin());
        if (alg == 0 && in.pkPQ.size() == PQPubKeySize(a) && PQKeyHash(a, in.pkEcdsa, in.pkPQ) == keyhash)
            alg = a;
    }
    if (alg == 0)
        return error("%s: coinstake keys do not match the stake output", __func__);

    // alg || len || ECDSA signature || post-quantum signature (exact sizes).
    const std::vector<unsigned char>& sig = block.vchBlockSig;
    if (sig.size() < 2 || sig[0] != alg)
        return error("%s: bad post-quantum block signature header", __func__);
    const size_t lenEcdsa = sig[1];
    if (sig.size() != 2 + lenEcdsa + PQSigSize(alg))
        return error("%s: bad post-quantum block signature size", __func__);
    const std::vector<unsigned char> sigEcdsa(sig.begin() + 2, sig.begin() + 2 + lenEcdsa);
    const std::vector<unsigned char> sigPQ(sig.begin() + 2 + lenEcdsa, sig.end());

    const uint256 hash = block.GetHash();
    const CPubKey pubkey(in.pkEcdsa);
    if (!pubkey.IsValid() || !pubkey.Verify(hash, sigEcdsa))
        return error("%s: ECDSA block signature invalid", __func__);
    const bool fValidPQ = (alg == PQ_ALG_MLDSA44) ?
            pqsig::MLDSA44_Verify(in.pkPQ, hash.begin(), hash.size(), PQ_BLOCK_CONTEXT, sigPQ) :
            pqsig::SLHDSA128s_Verify(in.pkPQ, hash.begin(), hash.size(), PQ_BLOCK_CONTEXT, sigPQ);
    if (!fValidPQ)
        return error("%s: post-quantum block signature invalid", __func__);
    return true;
}

bool SignBlockWithPQKey(CBlock& block, const CPQKey& key)
{
    const uint256 hash = block.GetHash();
    std::vector<unsigned char> sigEcdsa, sigPQ;
    if (!key.IsValid() || !key.GetEcdsaKey().Sign(hash, sigEcdsa) || sigEcdsa.size() > 0xff)
        return error("%s: ECDSA signing failed", __func__);
    if (!key.SignPQ(hash, PQ_BLOCK_CONTEXT, sigPQ))
        return error("%s: post-quantum signing failed", __func__);
    block.vchBlockSig.clear();
    block.vchBlockSig.push_back(key.GetAlg());
    block.vchBlockSig.push_back((unsigned char)sigEcdsa.size());
    block.vchBlockSig.insert(block.vchBlockSig.end(), sigEcdsa.begin(), sigEcdsa.end());
    block.vchBlockSig.insert(block.vchBlockSig.end(), sigPQ.begin(), sigPQ.end());
    return true;
}

/** Sign a block whose coinstake pays back to a post-quantum output, with the key that signed its input. */
static bool SignPQBlock(CBlock& block, const CKeyStore& keystore, const std::vector<valtype>& vSolutions)
{
    PQScriptSig in;
    if (!ParsePQScriptSig(block.vtx[1].vin[0].scriptSig, in))
        return error("%s: coinstake input is not signed with a post-quantum key", __func__);
    for (size_t k = 0; k + 1 < vSolutions.size(); k += 2) {
        if (vSolutions[k].size() != 1 || vSolutions[k + 1].size() != 32)
            continue;
        const unsigned char alg = vSolutions[k][0];
        if (!IsKnownPQAlgorithm(alg) || in.pkPQ.size() != PQPubKeySize(alg))
            continue;
        const uint256 keyhash(vSolutions[k + 1]);
        if (PQKeyHash(alg, in.pkEcdsa, in.pkPQ) != keyhash)
            continue;
        CPQKey key;
        if (!keystore.GetPQKey(keyhash, key))
            return error("%s: failed to get post-quantum key from keystore", __func__);
        return SignBlockWithPQKey(block, key);
    }
    return error("%s: coinstake keys do not match the stake output", __func__);
}

bool SignBlockWithKey(CBlock& block, const CKey& key)
{
    if (!key.Sign(block.GetHash(), block.vchBlockSig))
        return error("%s: failed to sign block hash with key", __func__);

    return true;
}

bool SignBlock(CBlock& block, const CKeyStore& keystore)
{
    CKeyID keyID;
    if (block.IsProofOfWork()) {
        bool fFoundID = false;
        for (const CTxOut& txout :block.vtx[0].vout) {
            if (!txout.GetKeyIDFromUTXO(keyID))
                continue;
            fFoundID = true;
            break;
        }
        if (!fFoundID)
            return error("%s: failed to find key for PoW", __func__);
    } else {
        txnouttype whichType;
        std::vector<valtype> vSolutions;
        if (Solver(block.vtx[1].vout[1].scriptPubKey, whichType, vSolutions) &&
                (whichType == TX_PQ || whichType == TX_PQ_COLDSTAKE))
            return SignPQBlock(block, keystore, vSolutions);
        if (!block.vtx[1].vout[1].GetKeyIDFromUTXO(keyID))
            return error("%s: failed to find key for PoS", __func__);
    }

    CKey key;
    if (!keystore.GetKey(keyID, key))
        return error("%s: failed to get key from keystore", __func__);

    return SignBlockWithKey(block, key);
}

bool CheckBlockSignature(const CBlock& block, const bool enableP2PKH, const bool enablePQ, const bool requirePQ)
{
    // if we have already a checkpoint newer than this block 
    // then bypass the signature check
    if (block.nTime <= Params().Checkpoints().nTimeLastCheckpoint)
        return true;

    if (block.IsProofOfWork())
        return block.vchBlockSig.empty();

    if (block.vchBlockSig.empty())
        return error("%s: vchBlockSig is empty!", __func__);

    /** Each block is signed by the private key of the input that is staked.
     * UTXO: The public key that signs must match the public key associated with the first utxo of the coinstake tx.
     */
    CPubKey pubkey;

    txnouttype whichType;
    std::vector<valtype> vSolutions;
    const CTxOut& txout = block.vtx[1].vout[1];
    if (!Solver(txout.scriptPubKey, whichType, vSolutions))
        return false;

    if (whichType == TX_PQ || whichType == TX_PQ_COLDSTAKE) {
        if (!enablePQ)
            return error("%s: post-quantum stake before the v5.5 upgrade", __func__);
        return CheckPQBlockSignature(block, vSolutions);
    }
    if (requirePQ)
        return error("%s: stake must use a post-quantum address after the v5.5 strict height", __func__);

    if (!enableP2PKH) {
        // Before v5 activation, P2PKH was always failing.
        if (whichType == TX_PUBKEYHASH) {
            return false;
        }
    }

    if (whichType == TX_PUBKEY) {
        valtype& vchPubKey = vSolutions[0];
        pubkey = CPubKey(vchPubKey);
    } else if (whichType == TX_PUBKEYHASH) {
        const CTxIn& txin = block.vtx[1].vin[0];
        // Check if the scriptSig is for a p2pk or a p2pkh
        if (txin.scriptSig.size() == 73) { // Sig size + DER signature size.
            // If the input is for a p2pk and the output is a p2pkh.
            // We don't have the pubkey to verify the block sig anywhere in this block.
            // p2pk scriptsig only contains the signature and p2pkh scriptpubkey only contain the hash.
            return false;
        } else {
            int start = 1 + (int) *txin.scriptSig.begin(); // skip sig
            pubkey = CPubKey(txin.scriptSig.begin()+start+1, txin.scriptSig.end());
        }
    } else if (whichType == TX_COLDSTAKE_LEGACY) {
        // pick the public key from the P2CS input
        const CTxIn& txin = block.vtx[1].vin[0];
        int start = 1 + (int) *txin.scriptSig.begin(); // skip sig
        start += 1 + (int) *(txin.scriptSig.begin()+start); // skip flag
        pubkey = CPubKey(txin.scriptSig.begin()+start+1, txin.scriptSig.end());
    }

    if (!pubkey.IsValid())
        return error("%s: invalid pubkey %s", __func__, HexStr(pubkey));

    return pubkey.Verify(block.GetHash(), block.vchBlockSig);
}
