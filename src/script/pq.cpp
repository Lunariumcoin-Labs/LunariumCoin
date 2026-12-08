// Copyright (c) 2026 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "script/pq.h"

#include "crypto/pq/pqsig.h"
#include "hash.h"

const std::string PQ_TX_CONTEXT = "XLN-PQ-v1/tx";

bool IsKnownPQAlgorithm(unsigned char alg)
{
    return alg == PQ_ALG_MLDSA44 || alg == PQ_ALG_SLHDSA128S;
}

size_t PQPubKeySize(unsigned char alg)
{
    switch (alg) {
    case PQ_ALG_MLDSA44: return pqsig::MLDSA44_PUBKEY_SIZE;
    case PQ_ALG_SLHDSA128S: return pqsig::SLHDSA128S_PUBKEY_SIZE;
    }
    return 0;
}

size_t PQSigSize(unsigned char alg)
{
    switch (alg) {
    case PQ_ALG_MLDSA44: return pqsig::MLDSA44_SIG_SIZE;
    case PQ_ALG_SLHDSA128S: return pqsig::SLHDSA128S_SIG_SIZE;
    }
    return 0;
}

uint256 PQKeyHash(unsigned char alg, const std::vector<unsigned char>& pkEcdsa, const std::vector<unsigned char>& pkPQ)
{
    CHash256 h;
    h.Write(&alg, 1);
    h.Write(pkEcdsa.data(), pkEcdsa.size());
    h.Write(pkPQ.data(), pkPQ.size());
    uint256 result;
    h.Finalize(result.begin());
    return result;
}

CScript GetScriptForPQ(unsigned char alg, const uint256& keyhash)
{
    // The algorithm is a small-integer opcode (OP_1 = 0x51 for alg 1), so the template is 35 bytes.
    CScript script;
    script << OP_PQCHECK << CScript::EncodeOP_N(alg) << ToByteVector(keyhash);
    return script;
}

CScript GetScriptForPQColdStake(const PQColdStakeKeys& keys)
{
    CScript script;
    script << OP_PQCOLDSTAKE << CScript::EncodeOP_N(keys.algStaker) << ToByteVector(keys.hashStaker)
           << CScript::EncodeOP_N(keys.algOwner) << ToByteVector(keys.hashOwner);
    return script;
}

bool MatchPayToPQColdStake(const CScript& script, PQColdStakeKeys& keys)
{
    if (script.size() != 69 || script[0] != OP_PQCOLDSTAKE || script[2] != 32 || script[36] != 32) return false;
    if (script[1] < OP_1 || script[1] > OP_16 || script[35] < OP_1 || script[35] > OP_16) return false;
    keys.algStaker = (unsigned char)CScript::DecodeOP_N((opcodetype)script[1]);
    std::copy(script.begin() + 3, script.begin() + 35, keys.hashStaker.begin());
    keys.algOwner = (unsigned char)CScript::DecodeOP_N((opcodetype)script[35]);
    std::copy(script.begin() + 37, script.end(), keys.hashOwner.begin());
    return true;
}

bool MatchPayToPQ(const CScript& script, unsigned char& alg, uint256& keyhash)
{
    if (script.size() != 35 || script[0] != OP_PQCHECK || script[2] != 32) return false;
    if (script[1] < OP_1 || script[1] > OP_16) return false;
    alg = (unsigned char)CScript::DecodeOP_N((opcodetype)script[1]);
    std::copy(script.begin() + 3, script.end(), keyhash.begin());
    return true;
}

CScript BuildPQScriptSig(const PQScriptSig& in)
{
    CScript s;
    s << in.sigEcdsa << in.pkEcdsa << in.sigPQ << in.pkPQ;
    return s;
}

bool ParsePQScriptSig(const CScript& scriptSig, PQScriptSig& out)
{
    std::vector<std::vector<unsigned char>> items;
    CScript::const_iterator pc = scriptSig.begin();
    opcodetype opcode;
    std::vector<unsigned char> data;
    while (pc < scriptSig.end()) {
        if (!scriptSig.GetOp(pc, opcode, data)) return false;
        if (opcode > OP_PUSHDATA4) return false; // data pushes only
        items.push_back(data);
        if (items.size() > 4) return false;
    }
    if (items.size() != 4) return false;
    out.sigEcdsa = items[0];
    out.pkEcdsa = items[1];
    out.sigPQ = items[2];
    out.pkPQ = items[3];
    // Canonical encoding only: re-encoding must give back the very same bytes,
    // so a third party cannot change the transaction id by re-encoding pushes.
    return BuildPQScriptSig(out) == scriptSig;
}
