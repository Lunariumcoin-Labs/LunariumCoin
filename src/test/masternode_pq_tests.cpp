// Copyright (c) 2026 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "base58.h"
#include "clientversion.h"
#include "crypto/pq/pqsig.h"
#include "script/standard.h"
#include "key.h"
#include "masternode.h"
#include "messagesigner.h"
#include "script/pq.h"
#include "streams.h"
#include "test/test_pivx.h"
#include "version.h"

#include <boost/test/unit_test.hpp>

/** BasicTestingSetup does not create the secp256k1 verification context. */
struct MNPQTestingSetup : public BasicTestingSetup {
    ECCVerifyHandle verifyHandle;
};

BOOST_FIXTURE_TEST_SUITE(masternode_pq_tests, MNPQTestingSetup)

namespace {

const std::string OPERATOR_SECRET = "pq:000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f";

struct Operator {
    CKey key;
    CPubKey pub;
    std::vector<unsigned char> pk, sk;
    explicit Operator(const std::string& secret)
    {
        BOOST_REQUIRE(CMessageSigner::GetKeysFromSecret(secret, key, pub));
        BOOST_REQUIRE(CMessageSigner::GetPQOperatorKeys(secret, pk, sk));
    }
};

CTxIn CollateralIn() { return CTxIn(uint256S("0x5555"), 1); }

/** A hybrid announcement with an SLH-DSA (vault) or ML-DSA post-quantum collateral. */
CMasternodeBroadcast MakeHybridMnb(const Operator& op, unsigned char algCollateral, CKey& collKey,
                                   std::vector<unsigned char>& collPk, std::vector<unsigned char>& collSk)
{
    collKey.MakeNewKey(true);
    unsigned char seed[48];
    for (unsigned i = 0; i < sizeof(seed); i++) seed[i] = (unsigned char)(0x40 + i);
    if (algCollateral == PQ_ALG_MLDSA44)
        BOOST_REQUIRE(pqsig::MLDSA44_KeyFromSeed(seed, collPk, collSk));
    else
        BOOST_REQUIRE(pqsig::SLHDSA128s_KeyFromSeed(seed, collPk, collSk));

    CTxIn vin = CollateralIn();
    CMasternodeBroadcast mnb(CService(), vin, collKey.GetPubKey(), op.pub, PROTOCOL_VERSION);
    CMasternodePing ping(vin);
    BOOST_REQUIRE(ping.SignHybrid(op.key, PQ_ALG_MLDSA44, op.sk));
    mnb.lastPing = ping;
    mnb.nCollateralAlg = algCollateral;
    mnb.vchPubKeyCollateralPQ = collPk;
    mnb.vchPubKeyMasternodePQ = op.pk;
    BOOST_REQUIRE(mnb.SignHybrid(collKey, algCollateral, collSk));
    return mnb;
}

} // namespace

BOOST_AUTO_TEST_CASE(pq_operator_secret)
{
    Operator a(OPERATOR_SECRET), b(OPERATOR_SECRET);
    // Deterministic: the same secret always gives the same keys.
    BOOST_CHECK(a.pub == b.pub && a.pk == b.pk);
    BOOST_CHECK(a.pub.IsCompressed());
    BOOST_CHECK_EQUAL(a.pk.size(), pqsig::MLDSA44_PUBKEY_SIZE);

    // A fresh secret has the documented format and works.
    const std::string fresh = CMessageSigner::MakePQOperatorSecret();
    BOOST_CHECK_EQUAL(fresh.size(), 67U);
    BOOST_CHECK(fresh.compare(0, 3, "pq:") == 0);
    Operator c(fresh);
    BOOST_CHECK(c.pk != a.pk);

    // Malformed secrets, and a legacy WIF secret, are not post-quantum operator secrets.
    std::vector<unsigned char> pk, sk;
    BOOST_CHECK(!CMessageSigner::GetPQOperatorKeys("pq:00", pk, sk));
    BOOST_CHECK(!CMessageSigner::GetPQOperatorKeys(OPERATOR_SECRET.substr(0, 66) + "g", pk, sk));
    CKey legacy;
    legacy.MakeNewKey(false);
    BOOST_CHECK(!CMessageSigner::GetPQOperatorKeys(EncodeSecret(legacy), pk, sk));
}

BOOST_AUTO_TEST_CASE(pq_hybrid_ping)
{
    Operator op(OPERATOR_SECRET);
    CTxIn vin = CollateralIn();
    CMasternodePing ping(vin);
    BOOST_REQUIRE(ping.SignHybrid(op.key, PQ_ALG_MLDSA44, op.sk));
    BOOST_CHECK_EQUAL(ping.nMessVersion, MessageVersion::MESS_VER_HYBRID);
    BOOST_CHECK(ping.CheckSignatureHybrid(op.pub, PQ_ALG_MLDSA44, op.pk));

    // The legacy check never accepts a hybrid message (no downgrade to ECDSA only).
    BOOST_CHECK(!ping.CheckSignature(op.pub));

    // Changed after signing, another operator's post-quantum key, missing PQ half.
    CMasternodePing later = ping;
    later.sigTime += 1;
    BOOST_CHECK(!later.CheckSignatureHybrid(op.pub, PQ_ALG_MLDSA44, op.pk));
    Operator other(CMessageSigner::MakePQOperatorSecret());
    BOOST_CHECK(!ping.CheckSignatureHybrid(op.pub, PQ_ALG_MLDSA44, other.pk));
    BOOST_CHECK(!ping.CheckSignatureHybrid(op.pub, 0, {}));

    // Serialization keeps the post-quantum half.
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << ping;
    CMasternodePing back;
    ss >> back;
    BOOST_CHECK(back.CheckSignatureHybrid(op.pub, PQ_ALG_MLDSA44, op.pk));

    // Operator checks against the masternode entry: a post-quantum operator needs the hybrid
    // signature, a legacy one refuses it.
    CMasternode mnPQ;
    mnPQ.pubKeyMasternode = op.pub;
    mnPQ.vchPubKeyMasternodePQ = op.pk;
    BOOST_CHECK(CheckOperatorSignature(ping, mnPQ));
    CMasternode mnLegacy;
    mnLegacy.pubKeyMasternode = op.pub;
    BOOST_CHECK(!CheckOperatorSignature(ping, mnLegacy));
}

BOOST_AUTO_TEST_CASE(pq_hybrid_announcement)
{
    Operator op(OPERATOR_SECRET);
    for (unsigned char alg : {PQ_ALG_MLDSA44, PQ_ALG_SLHDSA128S}) {
        CKey collKey;
        std::vector<unsigned char> collPk, collSk;
        CMasternodeBroadcast mnb = MakeHybridMnb(op, alg, collKey, collPk, collSk);
        BOOST_CHECK(mnb.CheckSignature());

        // The masternode is paid to, and its collateral is, the OP_PQCHECK output of the hybrid key.
        const std::vector<unsigned char> pkE(mnb.pubKeyCollateralAddress.begin(), mnb.pubKeyCollateralAddress.end());
        BOOST_CHECK(mnb.GetPayeeScript() == GetScriptForPQ(alg, PQKeyHash(alg, pkE, collPk)));
        // Shown as the collateral's Lq... address.
        BOOST_CHECK_EQUAL(mnb.GetPayeeString(), EncodeDestination(CPQDestination(alg, PQKeyHash(alg, pkE, collPk))));
        BOOST_CHECK(DecodeDestination(mnb.GetPayeeString()) == CTxDestination(CPQDestination(alg, PQKeyHash(alg, pkE, collPk))));

        // Every post-quantum field is covered by the collateral signature.
        CMasternodeBroadcast bad = mnb;
        bad.vchPubKeyMasternodePQ[0] ^= 1;
        BOOST_CHECK(!bad.CheckSignature());
        bad = mnb;
        bad.vin = CTxIn(uint256S("0x5555"), 2);
        BOOST_CHECK(!bad.CheckSignature());
        bad = mnb;
        bad.nCollateralAlg = (alg == PQ_ALG_MLDSA44) ? PQ_ALG_SLHDSA128S : PQ_ALG_MLDSA44;
        BOOST_CHECK(!bad.CheckSignature());

        // Network round trip.
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << mnb;
        CMasternodeBroadcast back;
        ss >> back;
        BOOST_CHECK(back.CheckSignature());
        BOOST_CHECK(back.vchPubKeyMasternodePQ == op.pk);
        BOOST_CHECK(back.lastPing.CheckSignatureHybrid(op.pub, PQ_ALG_MLDSA44, op.pk));
        BOOST_CHECK(back.GetHash() == mnb.GetHash());

        // Cache (mncache.dat) round trip.
        CDataStream sc(SER_DISK, CLIENT_VERSION);
        sc << static_cast<const CMasternode&>(mnb);
        CMasternode cached;
        sc >> cached;
        BOOST_CHECK(cached.GetPayeeScript() == mnb.GetPayeeScript());
        BOOST_CHECK(cached.vchPubKeyMasternodePQ == op.pk);
    }
}

BOOST_AUTO_TEST_CASE(legacy_announcement_unchanged)
{
    // A legacy announcement serializes exactly as before v5.5 (no extra fields).
    CKey coll, oper;
    coll.MakeNewKey(true);
    oper.MakeNewKey(false);
    CTxIn vin = CollateralIn();
    CMasternodeBroadcast mnb(CService(), vin, coll.GetPubKey(), oper.GetPubKey(), PROTOCOL_VERSION);
    mnb.nMessVersion = MessageVersion::MESS_VER_HASH;
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << mnb;
    const size_t nSize = ss.size();
    CDataStream legacy(SER_NETWORK, PROTOCOL_VERSION);
    legacy << mnb.vin << mnb.addr << mnb.pubKeyCollateralAddress << mnb.pubKeyMasternode << mnb.GetVchSig()
           << mnb.sigTime << mnb.protocolVersion << mnb.lastPing << mnb.nMessVersion;
    BOOST_CHECK_EQUAL(nSize, legacy.size());
    BOOST_CHECK(mnb.GetPayeeScript() == GetScriptForDestination(coll.GetPubKey().GetID()));
}

BOOST_AUTO_TEST_SUITE_END()
