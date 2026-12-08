// Copyright (c) 2014-2018 The Dash Core developers
// Copyright (c) 2018-2020 The PIVX developers
// Copyright (c) 2021-2022 The LUNARIUMCOIN Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "base58.h"
#include "crypto/pq/pqsig.h"
#include "hash.h"
#include "random.h"
#include "script/pq.h"
#include "main.h" // For strMessageMagic
#include "messagesigner.h"
#include "masternodeman.h"  // For GetPublicKey (of MN from its vin)
#include "tinyformat.h"
#include "utilstrencodings.h"

const std::string PQ_MN_CONTEXT = "XLN-PQ-v1/mn";

// A post-quantum operator secret is "pq:" + 32 random bytes in hex. Both keys derive from it:
//   ECDSA key      = SHA256("XLN/mnop/ecdsa" || seed)
//   ML-DSA-44 seed = SHA256("XLN/mnop/mldsa" || seed)
static bool ParsePQOperatorSeed(const std::string& strSecret, std::vector<unsigned char>& seedRet)
{
    if (strSecret.size() != 3 + 64 || strSecret.compare(0, 3, "pq:") != 0 || !IsHex(strSecret.substr(3)))
        return false;
    seedRet = ParseHex(strSecret.substr(3));
    return seedRet.size() == 32;
}

static uint256 DerivePQOperator(const std::string& tag, const std::vector<unsigned char>& seed)
{
    uint256 out;
    CSHA256().Write((const unsigned char*)tag.data(), tag.size()).Write(seed.data(), seed.size()).Finalize(out.begin());
    return out;
}

bool CMessageSigner::GetPQOperatorKeys(const std::string& strSecret, std::vector<unsigned char>& pkRet, std::vector<unsigned char>& skRet)
{
    std::vector<unsigned char> seed;
    if (!ParsePQOperatorSeed(strSecret, seed))
        return false;
    const uint256 xi = DerivePQOperator("XLN/mnop/mldsa", seed);
    return pqsig::MLDSA44_KeyFromSeed(xi.begin(), pkRet, skRet);
}

std::string CMessageSigner::MakePQOperatorSecret()
{
    while (true) {
        std::vector<unsigned char> seed(32);
        GetStrongRandBytes(seed.data(), seed.size());
        const std::string strSecret = "pq:" + HexStr(seed);
        CKey key;
        CPubKey pub;
        if (GetKeysFromSecret(strSecret, key, pub))
            return strSecret;
    }
}

bool CMessageSigner::GetKeysFromSecret(const std::string& strSecret, CKey& keyRet, CPubKey& pubkeyRet)
{
    std::vector<unsigned char> seed;
    if (ParsePQOperatorSeed(strSecret, seed)) {
        const uint256 k = DerivePQOperator("XLN/mnop/ecdsa", seed);
        keyRet.Set(k.begin(), k.end(), true);
        if (!keyRet.IsValid())
            return false;
        pubkeyRet = keyRet.GetPubKey();
        return true;
    }
    keyRet = DecodeSecret(strSecret);
    if (!keyRet.IsValid())
        return false;

    pubkeyRet = keyRet.GetPubKey();
    return true;
}

uint256 CMessageSigner::GetMessageHash(const std::string& strMessage)
{
    CHashWriter ss(SER_GETHASH, 0);
    ss << strMessageMagic;
    ss << strMessage;
    return ss.GetHash();
}

bool CMessageSigner::SignMessage(const std::string& strMessage, std::vector<unsigned char>& vchSigRet, const CKey& key)
{
    return CHashSigner::SignHash(GetMessageHash(strMessage), key, vchSigRet);
}

bool CMessageSigner::VerifyMessage(const CPubKey& pubkey, const std::vector<unsigned char>& vchSig, const std::string& strMessage, std::string& strErrorRet)
{
    return VerifyMessage(pubkey.GetID(), vchSig, strMessage, strErrorRet);
}

bool CMessageSigner::VerifyMessage(const CKeyID& keyID, const std::vector<unsigned char>& vchSig, const std::string& strMessage, std::string& strErrorRet)
{
    return CHashSigner::VerifyHash(GetMessageHash(strMessage), keyID, vchSig, strErrorRet);
}

bool CHashSigner::SignHash(const uint256& hash, const CKey& key, std::vector<unsigned char>& vchSigRet)
{
    return key.SignCompact(hash, vchSigRet);
}

bool CHashSigner::VerifyHash(const uint256& hash, const CPubKey& pubkey, const std::vector<unsigned char>& vchSig, std::string& strErrorRet)
{
    return VerifyHash(hash, pubkey.GetID(), vchSig, strErrorRet);
}

bool CHashSigner::VerifyHash(const uint256& hash, const CKeyID& keyID, const std::vector<unsigned char>& vchSig, std::string& strErrorRet)
{
    CPubKey pubkeyFromSig;
    if(!pubkeyFromSig.RecoverCompact(hash, vchSig)) {
        strErrorRet = "Error recovering public key.";
        return false;
    }

    if(pubkeyFromSig.GetID() != keyID) {
        strErrorRet = strprintf("Keys don't match: pubkey=%s, pubkeyFromSig=%s, hash=%s, vchSig=%s",
                EncodeDestination(keyID), EncodeDestination(pubkeyFromSig.GetID()),
                hash.ToString(), EncodeBase64(&vchSig[0], vchSig.size()));
        return false;
    }

    return true;
}

/** CSignedMessage Class
 *  Functions inherited by network signed-messages
 */

bool CSignedMessage::Sign(const CKey& key, const CPubKey& pubKey)
{
    std::string strError = "";

    if (Params().GetConsensus().NetworkUpgradeActive(chainActive.Height(), Consensus::UPGRADE_STAKE_MODIFIER_V2)) {
        nMessVersion = MessageVersion::MESS_VER_HASH;
        uint256 hash = GetSignatureHash();

        if (!CHashSigner::SignHash(hash, key, vchSig)) {
            return error("%s : SignHash() failed", __func__);
        }

        if (!CHashSigner::VerifyHash(hash, pubKey, vchSig, strError)) {
            return error("%s : VerifyHash() failed, error: %s", __func__, strError);
        }
    } else {
        nMessVersion = MessageVersion::MESS_VER_STRMESS;
        std::string strMessage = GetStrMessage();

        if (!CMessageSigner::SignMessage(strMessage, vchSig, key)) {
            return error("%s : SignMessage() failed", __func__);
        }

        if (!CMessageSigner::VerifyMessage(pubKey, vchSig, strMessage, strError)) {
            return error("%s : VerifyMessage() failed, error: %s\n", __func__, strError);
        }
    }

    return true;
}

bool CSignedMessage::Sign(const std::string strSignKey)
{
    CKey key;
    CPubKey pubkey;

    if (!CMessageSigner::GetKeysFromSecret(strSignKey, key, pubkey)) {
        return error("%s : Invalid strSignKey", __func__);
    }

    return Sign(key, pubkey);
}

bool CSignedMessage::SignHybrid(const CKey& key, unsigned char alg, const std::vector<unsigned char>& skPQ)
{
    nMessVersion = MessageVersion::MESS_VER_HYBRID;
    vchSigPQ.clear();
    const uint256 hash = GetSignatureHash();
    if (!CHashSigner::SignHash(hash, key, vchSig))
        return error("%s : SignHash() failed", __func__);
    bool fOk = true;
    if (alg == PQ_ALG_MLDSA44)
        fOk = pqsig::MLDSA44_Sign(skPQ, hash.begin(), hash.size(), PQ_MN_CONTEXT, vchSigPQ);
    else if (alg == PQ_ALG_SLHDSA128S)
        fOk = pqsig::SLHDSA128s_Sign(skPQ, hash.begin(), hash.size(), PQ_MN_CONTEXT, vchSigPQ);
    else if (alg != 0)
        fOk = false;
    if (!fOk)
        return error("%s : post-quantum signature failed (alg %d)", __func__, alg);
    std::string strError;
    if (!CHashSigner::VerifyHash(hash, key.GetPubKey(), vchSig, strError))
        return error("%s : VerifyHash() failed, error: %s", __func__, strError);
    return true;
}

bool CSignedMessage::CheckSignatureHybrid(const CPubKey& pubKey, unsigned char alg, const std::vector<unsigned char>& pkPQ) const
{
    if (nMessVersion != MessageVersion::MESS_VER_HYBRID)
        return false;
    const uint256 hash = GetSignatureHash();
    std::string strError;
    if (!CHashSigner::VerifyHash(hash, pubKey, vchSig, strError))
        return false;
    if (alg == 0)
        return vchSigPQ.empty();
    if (!IsKnownPQAlgorithm(alg) || pkPQ.size() != PQPubKeySize(alg) || vchSigPQ.size() != PQSigSize(alg))
        return false;
    return alg == PQ_ALG_MLDSA44 ?
            pqsig::MLDSA44_Verify(pkPQ, hash.begin(), hash.size(), PQ_MN_CONTEXT, vchSigPQ) :
            pqsig::SLHDSA128s_Verify(pkPQ, hash.begin(), hash.size(), PQ_MN_CONTEXT, vchSigPQ);
}

bool CSignedMessage::CheckSignature(const CPubKey& pubKey) const
{
    std::string strError = "";

    // Hybrid messages are only checked with CheckSignatureHybrid().
    if (nMessVersion == MessageVersion::MESS_VER_HYBRID || nMessVersion == MessageVersion::MESS_VER_PQ)
        return false;

    if (nMessVersion == MessageVersion::MESS_VER_HASH) {
        uint256 hash = GetSignatureHash();
        return CHashSigner::VerifyHash(hash, pubKey, vchSig, strError);
    }

    std::string strMessage = GetStrMessage();
    return CMessageSigner::VerifyMessage(pubKey, vchSig, strMessage, strError);
}

bool CSignedMessage::CheckSignature() const
{
    std::string strError = "";

    const CPubKey pubkey = GetPublicKey(strError);
    if (pubkey == CPubKey())
        return error("%s : %s", __func__, strError);

    return CheckSignature(pubkey);
}

const CPubKey CSignedMessage::GetPublicKey(std::string& strErrorRet) const
{
    const CTxIn vin = GetVin();
    CMasternode* pmn = mnodeman.Find(vin);
    if(pmn) {
        return pmn->pubKeyMasternode;
    }
    strErrorRet = strprintf("Unable to find masternode vin %s", vin.prevout.hash.GetHex());
    return CPubKey();
}

std::string CSignedMessage::GetSignatureBase64() const
{
    return EncodeBase64(&vchSig[0], vchSig.size());
}

void CSignedMessage::swap(CSignedMessage& first, CSignedMessage& second) // nothrow
{
    // enable ADL (not necessary in our case, but good practice)
    using std::swap;

    // by swapping the members of two classes,
    // the two classes are effectively swapped
    swap(first.vchSig, second.vchSig);
    swap(first.vchSigPQ, second.vchSigPQ);
    swap(first.nMessVersion, second.nMessVersion);
}

