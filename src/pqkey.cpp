// Copyright (c) 2026 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "pqkey.h"

#include "bech32.h"
#include "chainparams.h"
#include "crypto/pq/pqsig.h"
#include "crypto/sha256.h"
#include "crypto/sha512.h"
#include "random.h"
#include "script/pq.h"
#include "script/script.h"
#include "streams.h"
#include "support/cleanse.h"
#include "utilstrencodings.h"
#include "version.h"

#include <string.h>

namespace {

void Tagged256(const std::string& tag, const unsigned char* extra, size_t extraLen,
               const unsigned char* seed, unsigned char out[32])
{
    CSHA256 h;
    h.Write((const unsigned char*)tag.data(), tag.size());
    if (extraLen) h.Write(extra, extraLen);
    h.Write(seed, PQ_KEY_SEED_SIZE);
    h.Finalize(out);
}

} // namespace

bool CPQPubKey::IsValid() const
{
    return IsKnownPQAlgorithm(alg) && pkEcdsa.IsFullyValid() && pkEcdsa.IsCompressed() &&
           pkPQ.size() == PQPubKeySize(alg);
}

uint256 CPQPubKey::GetKeyHash() const
{
    return PQKeyHash(alg, ToByteVector(pkEcdsa), pkPQ);
}

CScript CPQPubKey::GetScript() const
{
    return GetScriptForPQ(alg, GetKeyHash());
}

CPQKey::~CPQKey()
{
    if (!skPQ.empty())
        memory_cleanse(skPQ.data(), skPQ.size());
}

CPQKey::CPQKey(const CPQKey& o) : alg(o.alg), seed(o.seed), keyEcdsa(o.keyEcdsa), skPQ(o.skPQ), pub(o.pub), fValid(o.fValid) {}

CPQKey& CPQKey::operator=(const CPQKey& o)
{
    if (this != &o) {
        if (!skPQ.empty())
            memory_cleanse(skPQ.data(), skPQ.size());
        alg = o.alg;
        seed = o.seed;
        keyEcdsa = o.keyEcdsa;
        skPQ = o.skPQ;
        pub = o.pub;
        fValid = o.fValid;
    }
    return *this;
}

bool CPQKey::Set(unsigned char algIn, const unsigned char* seed32)
{
    fValid = false;
    if (!IsKnownPQAlgorithm(algIn))
        return false;

    unsigned char k[32];
    Tagged256("XLN-PQ-v1/key/ecdsa", &algIn, 1, seed32, k);
    CKey ecdsa;
    ecdsa.Set(k, k + 32, true);
    memory_cleanse(k, sizeof(k));
    if (!ecdsa.IsValid())
        return false;

    std::vector<unsigned char> pk, sk;
    if (algIn == PQ_ALG_MLDSA44) {
        unsigned char xi[32];
        Tagged256("XLN-PQ-v1/key/mldsa", nullptr, 0, seed32, xi);
        const bool ok = pqsig::MLDSA44_KeyFromSeed(xi, pk, sk);
        memory_cleanse(xi, sizeof(xi));
        if (!ok) return false;
    } else {
        static const std::string tag = "XLN-PQ-v1/key/slhdsa";
        unsigned char s[64];
        CSHA512 h;
        h.Write((const unsigned char*)tag.data(), tag.size());
        h.Write(seed32, PQ_KEY_SEED_SIZE);
        h.Finalize(s);
        const bool ok = pqsig::SLHDSA128s_KeyFromSeed(s, pk, sk);
        memory_cleanse(s, sizeof(s));
        if (!ok) return false;
    }

    if (!skPQ.empty())
        memory_cleanse(skPQ.data(), skPQ.size());
    alg = algIn;
    seed.assign(seed32, seed32 + PQ_KEY_SEED_SIZE);
    keyEcdsa = ecdsa;
    skPQ.swap(sk);
    memory_cleanse(sk.data(), sk.size());
    pub.alg = algIn;
    pub.pkEcdsa = keyEcdsa.GetPubKey();
    pub.pkPQ = pk;
    fValid = pub.IsValid();
    return fValid;
}

bool CPQKey::MakeNew(unsigned char algIn)
{
    for (int i = 0; i < 16; i++) {
        unsigned char s[PQ_KEY_SEED_SIZE];
        GetStrongRandBytes(s, sizeof(s));
        const bool ok = Set(algIn, s);
        memory_cleanse(s, sizeof(s));
        if (ok) return true;
        if (!IsKnownPQAlgorithm(algIn)) return false;
    }
    return false;
}

bool CPQKey::SignPQ(const uint256& hash, const std::string& ctx, std::vector<unsigned char>& sigOut) const
{
    if (!fValid) return false;
    bool ok;
    if (alg == PQ_ALG_MLDSA44) {
        ok = pqsig::MLDSA44_Sign(skPQ, hash.begin(), hash.size(), ctx, sigOut) &&
             pqsig::MLDSA44_Verify(pub.pkPQ, hash.begin(), hash.size(), ctx, sigOut);
    } else {
        ok = pqsig::SLHDSA128s_Sign(skPQ, hash.begin(), hash.size(), ctx, sigOut) &&
             pqsig::SLHDSA128s_Verify(pub.pkPQ, hash.begin(), hash.size(), ctx, sigOut);
    }
    return ok;
}

bool CPQKey::SignTx(const uint256& sighash, int nHashType, PQScriptSig& out) const
{
    if (!fValid) return false;
    if (!keyEcdsa.Sign(sighash, out.sigEcdsa))
        return false;
    out.sigEcdsa.push_back((unsigned char)nHashType);
    if (!SignPQ(sighash, PQ_TX_CONTEXT, out.sigPQ))
        return false;
    out.sigPQ.push_back((unsigned char)nHashType);
    out.pkEcdsa = ToByteVector(pub.pkEcdsa);
    out.pkPQ = pub.pkPQ;
    return true;
}

static bool ConvertBits8to5(const std::vector<unsigned char>& in, std::vector<unsigned char>& out)
{
    int acc = 0, bits = 0;
    for (unsigned char v : in) {
        acc = ((acc << 8) | v) & 0xfff;
        bits += 8;
        while (bits >= 5) {
            bits -= 5;
            out.push_back((acc >> bits) & 31);
        }
    }
    if (bits) out.push_back((acc << (5 - bits)) & 31);
    return true;
}

static bool ConvertBits5to8(const std::vector<unsigned char>& in, size_t from, std::vector<unsigned char>& out)
{
    int acc = 0, bits = 0;
    for (size_t i = from; i < in.size(); i++) {
        const unsigned char v = in[i];
        if (v >> 5) return false;
        acc = ((acc << 5) | v) & 0xfff;
        bits += 5;
        while (bits >= 8) {
            bits -= 8;
            out.push_back((acc >> bits) & 255);
        }
    }
    // Strict: no leftover full byte and zero padding bits.
    return bits < 5 && ((acc << (8 - bits)) & 255) == 0;
}

std::string EncodePQData(const std::string& hrp, unsigned char version, const unsigned char* data, size_t len)
{
    std::vector<unsigned char> values;
    values.push_back(version);
    ConvertBits8to5(std::vector<unsigned char>(data, data + len), values);
    return bech32::EncodeM(hrp, values);
}

bool DecodePQData(const std::string& str, const std::string& hrp, unsigned char& version, std::vector<unsigned char>& data, size_t len)
{
    if (str.size() > 90) return false;
    const auto dec = bech32::DecodeM(str);
    if (dec.first != hrp || dec.second.empty()) return false;
    version = dec.second[0];
    data.clear();
    if (!ConvertBits5to8(dec.second, 1, data)) return false;
    return data.size() == len;
}

const std::string PQ_MSG_CONTEXT = "XLN-PQ-v1/msg";

bool SignPQMessageHash(const CPQKey& key, const uint256& msgHash, std::vector<unsigned char>& out)
{
    if (!key.IsValid()) return false;
    std::vector<unsigned char> sigEcdsa, sigPQ;
    if (!key.GetEcdsaKey().Sign(msgHash, sigEcdsa) || !key.SignPQ(msgHash, PQ_MSG_CONTEXT, sigPQ))
        return false;
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    const unsigned char version = 1;
    ss << version << key.GetPubKey() << sigEcdsa << sigPQ;
    out.assign(ss.begin(), ss.end());
    return true;
}

bool VerifyPQMessageHash(unsigned char alg, const uint256& keyhash, const uint256& msgHash, const std::vector<unsigned char>& blob)
{
    try {
        CDataStream ss(blob, SER_NETWORK, PROTOCOL_VERSION);
        unsigned char version;
        CPQPubKey pub;
        std::vector<unsigned char> sigEcdsa, sigPQ;
        ss >> version >> pub >> sigEcdsa >> sigPQ;
        if (version != 1 || !ss.empty() || pub.alg != alg || !pub.IsValid() || pub.GetKeyHash() != keyhash)
            return false;
        if (!pub.pkEcdsa.Verify(msgHash, sigEcdsa))
            return false;
        if (alg == PQ_ALG_MLDSA44)
            return pqsig::MLDSA44_Verify(pub.pkPQ, msgHash.begin(), msgHash.size(), PQ_MSG_CONTEXT, sigPQ);
        return pqsig::SLHDSA128s_Verify(pub.pkPQ, msgHash.begin(), msgHash.size(), PQ_MSG_CONTEXT, sigPQ);
    } catch (const std::exception&) {
        return false;
    }
}

std::string EncodePQSecret(const CPQKey& key)
{
    if (!key.IsValid()) return "";
    return EncodePQData(Params().PQSecretHRP(), key.GetAlg(), key.GetSeed().data(), key.GetSeed().size());
}

bool DecodePQSecret(const std::string& str, CPQKey& keyOut)
{
    unsigned char alg;
    std::vector<unsigned char> data;
    if (!DecodePQData(str, Params().PQSecretHRP(), alg, data, PQ_KEY_SEED_SIZE))
        return false;
    const bool ok = keyOut.Set(alg, data.data());
    memory_cleanse(data.data(), data.size());
    return ok;
}
