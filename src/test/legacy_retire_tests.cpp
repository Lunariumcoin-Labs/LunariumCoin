// Copyright (c) 2026 The LunariumCoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// v5.5: legacy addresses are retired (owner decision 2026-12-08).
//  - from UPGRADE_V55_PQ nothing may be paid to a legacy address;
//  - from UPGRADE_V55_PQ_STRICT (2 months later) legacy coins cannot be spent.

#include "chainparams.h"
#include "coins.h"
#include "consensus/consensus.h"
#include "consensus/validation.h"
#include "key.h"
#include "main.h"
#include "primitives/transaction.h"
#include "script/pq.h"
#include "script/standard.h"
#include "spork.h"
#include "test/test_pivx.h"

#include <boost/test/unit_test.hpp>

namespace {

const int H_PQ = 1000;
const int H_STRICT = H_PQ + V55_MIGRATION_WINDOW_BLOCKS;

struct RetireSetup : public BasicTestingSetup {
    RetireSetup()
    {
        SelectParams(CBaseChainParams::REGTEST);
        UpdateNetworkUpgradeParameters(Consensus::UPGRADE_V55_PQ, H_PQ);
        UpdateNetworkUpgradeParameters(Consensus::UPGRADE_V55_PQ_STRICT, H_STRICT);
    }
    ~RetireSetup()
    {
        UpdateNetworkUpgradeParameters(Consensus::UPGRADE_V55_PQ, Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);
        UpdateNetworkUpgradeParameters(Consensus::UPGRADE_V55_PQ_STRICT, Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);
        SelectParams(CBaseChainParams::MAIN);
    }
};

CKey NewKey()
{
    CKey k;
    k.MakeNewKey(true);
    return k;
}

const CScript PQ_SCRIPT = GetScriptForPQ(PQ_ALG_MLDSA44, uint256S("0x1111"));
const CScript PQ_SCRIPT2 = GetScriptForPQ(PQ_ALG_SLHDSA128S, uint256S("0x2222"));

/** View holding one coin with the given script at outpoint (prev, 0). */
void AddPrev(CCoinsViewCache& view, const uint256& prev, const CScript& script, CAmount value = 100 * COIN)
{
    view.AddCoin(COutPoint(prev, 0), Coin(CTxOut(value, script), 1, false, false), false);
}

CMutableTransaction Pay(const uint256& prev, const CScript& to)
{
    CMutableTransaction tx;
    tx.vin.resize(1);
    tx.vin[0].prevout = COutPoint(prev, 0);
    tx.vout.resize(1);
    tx.vout[0].nValue = 99 * COIN;
    tx.vout[0].scriptPubKey = to;
    return tx;
}

/** Coinstake: empty marker, then the given outputs. */
CMutableTransaction Stake(const uint256& prev, const std::vector<CScript>& outs)
{
    CMutableTransaction tx;
    tx.vin.resize(1);
    tx.vin[0].prevout = COutPoint(prev, 0);
    tx.vout.resize(1);
    tx.vout[0].SetEmpty();
    for (const CScript& s : outs)
        tx.vout.emplace_back(50 * COIN, s);
    return tx;
}

bool Ok(const CMutableTransaction& tx, const CCoinsViewCache& view, int nHeight, std::string* reason = nullptr)
{
    CValidationState state;
    const bool ok = CheckLegacyAddressRules(CTransaction(tx), view, nHeight, state);
    if (reason) *reason = state.GetRejectReason();
    return ok;
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(legacy_retire_tests, RetireSetup)

BOOST_AUTO_TEST_CASE(window_is_two_months)
{
    // 60 days of 1-minute blocks.
    BOOST_CHECK_EQUAL(V55_MIGRATION_WINDOW_BLOCKS, 86400);
    BOOST_CHECK_EQUAL(Params().GetConsensus().nTargetSpacing, 60);
    // Every network with both heights set keeps exactly this window.
    for (const CBaseChainParams::Network net : {CBaseChainParams::MAIN, CBaseChainParams::TESTNET}) {
        SelectParams(net);
        const Consensus::Params& c = Params().GetConsensus();
        const int a = c.vUpgrades[Consensus::UPGRADE_V55_PQ].nActivationHeight;
        const int b = c.vUpgrades[Consensus::UPGRADE_V55_PQ_STRICT].nActivationHeight;
        if (a != Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT || b != Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT)
            BOOST_CHECK_MESSAGE(b - a == V55_MIGRATION_WINDOW_BLOCKS, "strict height must be H_PQ + 2 months on network " << (int)net);
    }
    SelectParams(CBaseChainParams::REGTEST);
}

BOOST_AUTO_TEST_CASE(pq_spork_key_set_when_scheduled)
{
    // A network that schedules v5.5 must carry a 32-byte SLH-DSA spork public key.
    for (const CBaseChainParams::Network net : {CBaseChainParams::MAIN, CBaseChainParams::TESTNET, CBaseChainParams::REGTEST}) {
        SelectParams(net);
        BOOST_CHECK_MESSAGE(SporkPQKeyConfigured(Params().GetConsensus()), "v5.5 scheduled without a PQ spork key on network " << (int)net);
    }
    // The check itself: a scheduled upgrade with an empty key is refused.
    SelectParams(CBaseChainParams::REGTEST);
    Consensus::Params c = Params().GetConsensus();
    c.vUpgrades[Consensus::UPGRADE_V55_PQ].nActivationHeight = 1000;
    BOOST_CHECK(SporkPQKeyConfigured(c));
    c.strSporkPubKeyPQ = "";
    BOOST_CHECK(!SporkPQKeyConfigured(c));
    c.strSporkPubKeyPQ = "00";
    BOOST_CHECK(!SporkPQKeyConfigured(c));
    c.vUpgrades[Consensus::UPGRADE_V55_PQ].nActivationHeight = Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
    BOOST_CHECK(SporkPQKeyConfigured(c));
}

BOOST_AUTO_TEST_CASE(before_upgrade_nothing_changes)
{
    CCoinsView base;
    CCoinsViewCache view(&base);
    const uint256 prev = uint256S("0xa1");
    const CScript legacy = GetScriptForDestination(NewKey().GetPubKey().GetID());
    AddPrev(view, prev, legacy);
    BOOST_CHECK(Ok(Pay(prev, GetScriptForDestination(NewKey().GetPubKey().GetID())), view, H_PQ - 1));
}

BOOST_AUTO_TEST_CASE(migration_window)
{
    CCoinsView base;
    CCoinsViewCache view(&base);
    const CKey k = NewKey();
    const CScript legacy = GetScriptForDestination(k.GetPubKey().GetID());
    const CScript other = GetScriptForDestination(NewKey().GetPubKey().GetID());
    const uint256 prevL = uint256S("0xb1"), prevQ = uint256S("0xb2");
    AddPrev(view, prevL, legacy);
    AddPrev(view, prevQ, PQ_SCRIPT);
    std::string reason;

    for (const int h : {H_PQ, H_STRICT - 1}) {
        // Legacy coins migrate to post-quantum addresses.
        BOOST_CHECK(Ok(Pay(prevL, PQ_SCRIPT), view, h));
        // Nobody can pay a legacy address any more, from either kind of coin.
        BOOST_CHECK(!Ok(Pay(prevL, other), view, h, &reason));
        BOOST_CHECK_EQUAL(reason, "bad-txns-legacy-output");
        BOOST_CHECK(!Ok(Pay(prevQ, other), view, h));
        BOOST_CHECK(Ok(Pay(prevQ, PQ_SCRIPT2), view, h));
        // A change output to a legacy address is refused too.
        CMutableTransaction two = Pay(prevL, PQ_SCRIPT);
        two.vout.emplace_back(1 * COIN, legacy);
        BOOST_CHECK(!Ok(two, view, h));
        // Data carriers hold no coins and stay allowed.
        CMutableTransaction data = Pay(prevQ, PQ_SCRIPT);
        data.vout.emplace_back(0, CScript() << OP_RETURN << std::vector<unsigned char>(8, 1));
        BOOST_CHECK(Ok(data, view, h));

        // A legacy staker may restake to its own key (P2PKH or P2PK), not elsewhere.
        BOOST_CHECK(Ok(Stake(prevL, {legacy, legacy}), view, h));
        BOOST_CHECK(Ok(Stake(prevL, {GetScriptForRawPubKey(k.GetPubKey()), PQ_SCRIPT}), view, h));
        BOOST_CHECK(!Ok(Stake(prevL, {legacy, other}), view, h));
        // A post-quantum stake pays only post-quantum scripts.
        BOOST_CHECK(Ok(Stake(prevQ, {PQ_SCRIPT, PQ_SCRIPT2}), view, h));
        BOOST_CHECK(!Ok(Stake(prevQ, {PQ_SCRIPT, legacy}), view, h));
    }

    // Coinbase (proof of stake: empty) is fine; a coinbase paying a legacy address is not.
    CMutableTransaction cb;
    cb.vin.resize(1);
    cb.vin[0].prevout.SetNull();
    cb.vout.resize(1);
    cb.vout[0].SetEmpty();
    BOOST_CHECK(Ok(cb, view, H_PQ));
    cb.vout[0] = CTxOut(1 * COIN, legacy);
    BOOST_CHECK(!Ok(cb, view, H_PQ));
}

BOOST_AUTO_TEST_CASE(after_window_legacy_coins_are_frozen)
{
    CCoinsView base;
    CCoinsViewCache view(&base);
    const CKey k = NewKey();
    const CScript legacy = GetScriptForDestination(k.GetPubKey().GetID());
    const uint256 prevL = uint256S("0xc1"), prevQ = uint256S("0xc2");
    AddPrev(view, prevL, legacy);
    AddPrev(view, prevQ, PQ_SCRIPT);
    std::string reason;

    BOOST_CHECK(!Ok(Pay(prevL, PQ_SCRIPT), view, H_STRICT, &reason));
    BOOST_CHECK_EQUAL(reason, "bad-txns-legacy-input");
    BOOST_CHECK(!Ok(Stake(prevL, {legacy, legacy}), view, H_STRICT));
    BOOST_CHECK(Ok(Pay(prevQ, PQ_SCRIPT2), view, H_STRICT));
    BOOST_CHECK(Ok(Stake(prevQ, {PQ_SCRIPT, PQ_SCRIPT}), view, H_STRICT));
}

BOOST_AUTO_TEST_SUITE_END()
