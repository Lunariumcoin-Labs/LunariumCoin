// Copyright (c) 2026 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "chainparams.h"
#include "consensus/upgrades.h"
#include "crypto/pq/pqsig.h"
#include "crypto/sha256.h"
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
    BOOST_CHECK_EQUAL(mldsa, "PIN_MLDSA44");
    BOOST_CHECK_EQUAL(slhdsa, "PIN_SLHDSA128S");
}

BOOST_AUTO_TEST_CASE(v55_upgrade_not_scheduled_on_mainnet)
{
    // Until the release is scheduled, v5.5 rules must stay off on mainnet and testnet.
    for (const std::string& net : {CBaseChainParams::MAIN, CBaseChainParams::TESTNET}) {
        SelectParams(net);
        const Consensus::Params& c = Params().GetConsensus();
        BOOST_CHECK_EQUAL(c.vUpgrades[Consensus::UPGRADE_V55_PQ].nActivationHeight, Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);
        BOOST_CHECK_EQUAL(c.vUpgrades[Consensus::UPGRADE_V55_PQ_STRICT].nActivationHeight, Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);
        BOOST_CHECK(!c.NetworkUpgradeActive(2000000, Consensus::UPGRADE_V55_PQ));
    }
    SelectParams(CBaseChainParams::MAIN);
}

BOOST_AUTO_TEST_SUITE_END()
