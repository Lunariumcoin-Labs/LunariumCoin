// Copyright (c) 2026 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "chainparams.h"
#include "consensus/upgrades.h"
#include "crypto/pq/pqsig.h"
#include "crypto/sha256.h"
#include "spork.h"
#include "streams.h"
#include "version.h"
#include "test/test_pivx.h"
#include "utilstrencodings.h"

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(pqsig_tests, BasicTestingSetup)

static std::string Sha256Hex(const std::vector<unsigned char>& v)
{
    unsigned char h[CSHA256::OUTPUT_SIZE];
    CSHA256().Write(v.data(), v.size()).Finalize(h);
    return HexStr(h, h + sizeof(h));
}

BOOST_AUTO_TEST_CASE(pqsig_selftest)
{
    BOOST_CHECK(pqsig::SelfTest());
}

BOOST_AUTO_TEST_CASE(mldsa44_roundtrip)
{
    unsigned char seed[32];
    for (unsigned i = 0; i < sizeof(seed); i++) seed[i] = (unsigned char)(0xA0 + i);
    std::vector<unsigned char> pk, sk, sig;
    BOOST_REQUIRE(pqsig::MLDSA44_KeyFromSeed(seed, pk, sk));
    BOOST_CHECK_EQUAL(pk.size(), pqsig::MLDSA44_PUBKEY_SIZE);
    BOOST_CHECK_EQUAL(sk.size(), pqsig::MLDSA44_SECKEY_SIZE);

    const std::vector<unsigned char> msg(100, 0x42);
    BOOST_REQUIRE(pqsig::MLDSA44_Sign(sk, msg.data(), msg.size(), "XLN/tx", sig));
    BOOST_CHECK_EQUAL(sig.size(), pqsig::MLDSA44_SIG_SIZE);
    BOOST_CHECK(pqsig::MLDSA44_Verify(pk, msg.data(), msg.size(), "XLN/tx", sig));
    // Wrong context, wrong message, wrong key, truncated signature: all rejected.
    BOOST_CHECK(!pqsig::MLDSA44_Verify(pk, msg.data(), msg.size(), "XLN/block", sig));
    std::vector<unsigned char> msg2 = msg;
    msg2[0] ^= 1;
    BOOST_CHECK(!pqsig::MLDSA44_Verify(pk, msg2.data(), msg2.size(), "XLN/tx", sig));
    std::vector<unsigned char> pk2 = pk;
    pk2[5] ^= 1;
    BOOST_CHECK(!pqsig::MLDSA44_Verify(pk2, msg.data(), msg.size(), "XLN/tx", sig));
    std::vector<unsigned char> sig2(sig.begin(), sig.end() - 1);
    BOOST_CHECK(!pqsig::MLDSA44_Verify(pk, msg.data(), msg.size(), "XLN/tx", sig2));

    // Hedged signing: two signatures of the same message differ, both verify.
    std::vector<unsigned char> sigb;
    BOOST_REQUIRE(pqsig::MLDSA44_Sign(sk, msg.data(), msg.size(), "XLN/tx", sigb));
    BOOST_CHECK(sig != sigb);
    BOOST_CHECK(pqsig::MLDSA44_Verify(pk, msg.data(), msg.size(), "XLN/tx", sigb));
}

BOOST_AUTO_TEST_CASE(slhdsa128s_roundtrip)
{
    unsigned char seed[48];
    for (unsigned i = 0; i < sizeof(seed); i++) seed[i] = (unsigned char)(0x10 + i);
    std::vector<unsigned char> pk, sk, sig;
    BOOST_REQUIRE(pqsig::SLHDSA128s_KeyFromSeed(seed, pk, sk));
    BOOST_CHECK_EQUAL(pk.size(), pqsig::SLHDSA128S_PUBKEY_SIZE);
    BOOST_CHECK_EQUAL(sk.size(), pqsig::SLHDSA128S_SECKEY_SIZE);
    // FIPS 205: PK = PK.seed || PK.root and SK = SK.seed || SK.prf || PK.
    BOOST_CHECK(std::equal(pk.begin(), pk.begin() + 16, seed + 32));
    BOOST_CHECK(std::equal(sk.begin(), sk.begin() + 32, seed));
    BOOST_CHECK(std::equal(sk.begin() + 32, sk.end(), pk.begin()));

    const std::vector<unsigned char> msg(64, 0x5A);
    BOOST_REQUIRE(pqsig::SLHDSA128s_Sign(sk, msg.data(), msg.size(), "XLN/spork", sig));
    BOOST_CHECK_EQUAL(sig.size(), pqsig::SLHDSA128S_SIG_SIZE);
    BOOST_CHECK(pqsig::SLHDSA128s_Verify(pk, msg.data(), msg.size(), "XLN/spork", sig));
    BOOST_CHECK(!pqsig::SLHDSA128s_Verify(pk, msg.data(), msg.size(), "XLN/tx", sig));
    std::vector<unsigned char> msg2 = msg;
    msg2[63] ^= 0x80;
    BOOST_CHECK(!pqsig::SLHDSA128s_Verify(pk, msg2.data(), msg2.size(), "XLN/spork", sig));
}

BOOST_AUTO_TEST_CASE(pq_keys_are_stable)
{
    // Pins the deterministic key derivation, so an accidental change of the
    // vendored libraries (which would invalidate wallet backups) is caught.
    unsigned char seed[48];
    for (unsigned i = 0; i < sizeof(seed); i++) seed[i] = (unsigned char)i;
    std::vector<unsigned char> pk, sk;
    BOOST_REQUIRE(pqsig::MLDSA44_KeyFromSeed(seed, pk, sk));
    const std::string mldsa = Sha256Hex(pk);
    BOOST_REQUIRE(pqsig::SLHDSA128s_KeyFromSeed(seed, pk, sk));
    const std::string slhdsa = Sha256Hex(pk);
    BOOST_TEST_MESSAGE("ML-DSA-44 pk sha256: " + mldsa);
    BOOST_TEST_MESSAGE("SLH-DSA-SHA2-128s pk sha256: " + slhdsa);
    BOOST_CHECK_EQUAL(mldsa, "9f107644c1084526af3bc8098680b05499a2325a644e388fb4f970e058d19d46");
    BOOST_CHECK_EQUAL(slhdsa, "9d5b69aa74c4939468bae5108568a4d0926f2532c96b0742eda0a7eff4c99c3e");
}

BOOST_AUTO_TEST_CASE(v55_upgrade_schedule)
{
    // Mainnet: v5.5 activates at 1,700,000 and the migration window ends 2 months later.
    SelectParams(CBaseChainParams::MAIN);
    {
        const Consensus::Params& c = Params().GetConsensus();
        BOOST_CHECK_EQUAL(c.vUpgrades[Consensus::UPGRADE_V55_PQ].nActivationHeight, 1700000);
        BOOST_CHECK_EQUAL(c.vUpgrades[Consensus::UPGRADE_V55_PQ_STRICT].nActivationHeight, 1786400);
        BOOST_CHECK(!c.NetworkUpgradeActive(1699999, Consensus::UPGRADE_V55_PQ));
        BOOST_CHECK(c.NetworkUpgradeActive(1700000, Consensus::UPGRADE_V55_PQ));
        BOOST_CHECK(!c.NetworkUpgradeActive(1786399, Consensus::UPGRADE_V55_PQ_STRICT));
        BOOST_CHECK(c.NetworkUpgradeActive(1786400, Consensus::UPGRADE_V55_PQ_STRICT));
        BOOST_CHECK(!c.strSporkPubKeyPQ.empty());
    }
    // Testnet: not scheduled.
    SelectParams(CBaseChainParams::TESTNET);
    {
        const Consensus::Params& c = Params().GetConsensus();
        BOOST_CHECK(c.vUpgrades[Consensus::UPGRADE_V55_PQ].nActivationHeight == Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);
        BOOST_CHECK(c.vUpgrades[Consensus::UPGRADE_V55_PQ_STRICT].nActivationHeight == Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);
    }
    SelectParams(CBaseChainParams::MAIN);
}

BOOST_AUTO_TEST_CASE(spork_pq_signature)
{
    // The regtest spork key is derived from a public, fixed seed (bytes 0x00..0x2f),
    // so tests can sign sporks. Never use this seed on mainnet or testnet.
    SelectParams(CBaseChainParams::REGTEST);
    unsigned char seed[48];
    for (unsigned i = 0; i < sizeof(seed); i++) seed[i] = (unsigned char)i;
    std::vector<unsigned char> pk, sk;
    BOOST_REQUIRE(pqsig::SLHDSA128s_KeyFromSeed(seed, pk, sk));
    BOOST_TEST_MESSAGE("regtest spork PQ pubkey: " + HexStr(pk));
    BOOST_CHECK_EQUAL(HexStr(pk), Params().GetConsensus().strSporkPubKeyPQ);

    CSporkMessage spork(SPORK_8_MASTERNODE_PAYMENT_ENFORCEMENT, 0, 1700000000);
    BOOST_REQUIRE(spork.SignPQ(sk));
    BOOST_CHECK_EQUAL(spork.nMessVersion, MessageVersion::MESS_VER_PQ);
    BOOST_CHECK(spork.CheckSignaturePQ());

    // Serialization round trip keeps the signature valid.
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << spork;
    CSporkMessage spork2;
    ss >> spork2;
    BOOST_CHECK(spork2.CheckSignaturePQ());

    // Any change to the signed fields invalidates it.
    spork2.nValue = 1;
    BOOST_CHECK(!spork2.CheckSignaturePQ());

    // A key that is not the network's is rejected.
    seed[0] ^= 1;
    std::vector<unsigned char> pk3, sk3;
    BOOST_REQUIRE(pqsig::SLHDSA128s_KeyFromSeed(seed, pk3, sk3));
    CSporkMessage spork3(SPORK_8_MASTERNODE_PAYMENT_ENFORCEMENT, 0, 1700000000);
    BOOST_REQUIRE(spork3.SignPQ(sk3));
    BOOST_CHECK(!spork3.CheckSignaturePQ());

    // An ECDSA-era spork is never accepted as post-quantum.
    CSporkMessage legacy(SPORK_8_MASTERNODE_PAYMENT_ENFORCEMENT, 0, 1700000000);
    BOOST_CHECK(!legacy.CheckSignaturePQ());
    SelectParams(CBaseChainParams::MAIN);
}

BOOST_AUTO_TEST_SUITE_END()
