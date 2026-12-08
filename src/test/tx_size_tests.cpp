// Copyright (c) 2026 The LunariumCoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "chainparams.h"
#include "consensus/consensus.h"
#include "consensus/tx_verify.h"
#include "consensus/validation.h"
#include "main.h"
#include "primitives/transaction.h"
#include "test/test_pivx.h"

#include <boost/test/unit_test.hpp>

namespace {

// A transaction with nIn inputs, each carrying nScriptSig bytes, and one output
// padded with nPad bytes of script.
CMutableTransaction MakeTx(size_t nIn, size_t nScriptSig, size_t nPad)
{
    CMutableTransaction tx;
    tx.vin.resize(nIn);
    for (size_t i = 0; i < nIn; i++) {
        tx.vin[i].prevout = COutPoint(uint256S("01"), (uint32_t)i);
        tx.vin[i].scriptSig = CScript() << std::vector<unsigned char>(nScriptSig, 0x01);
    }
    tx.vout.resize(1);
    tx.vout[0].nValue = 1 * COIN;
    tx.vout[0].scriptPubKey = CScript() << OP_RETURN << std::vector<unsigned char>(nPad, 0x02);
    return tx;
}

unsigned int Size(const CMutableTransaction& tx)
{
    return ::GetSerializeSize(CTransaction(tx), SER_NETWORK, PROTOCOL_VERSION);
}

struct RegTestSetup : public BasicTestingSetup {
    RegTestSetup() { SelectParams(CBaseChainParams::REGTEST); }
    ~RegTestSetup()
    {
        UpdateNetworkUpgradeParameters(Consensus::UPGRADE_V55_PQ, Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);
        SelectParams(CBaseChainParams::MAIN);
    }
};

} // namespace

BOOST_FIXTURE_TEST_SUITE(tx_size_tests, RegTestSetup)

BOOST_AUTO_TEST_CASE(sighash_cost)
{
    // Cost = inputs x (size - scriptSig bytes): scriptSigs do not count.
    CMutableTransaction a = MakeTx(10, 100, 0);
    CMutableTransaction b = MakeTx(10, 500, 0);
    BOOST_CHECK(GetTxSighashCost(CTransaction(a)) == GetTxSighashCost(CTransaction(b)));
    uint64_t nScriptSigs = 0;
    for (const CTxIn& in : a.vin) nScriptSigs += in.scriptSig.size();
    BOOST_CHECK(GetTxSighashCost(CTransaction(a)) == 10 * (Size(a) - nScriptSigs));
}

BOOST_AUTO_TEST_CASE(size_before_v55)
{
    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_V55_PQ, 1000);
    CValidationState state;

    // Exactly the old limit and below: valid.
    CMutableTransaction ok = MakeTx(1, 72, 140000);
    BOOST_CHECK(Size(ok) <= MAX_STANDARD_TX_SIZE);
    BOOST_CHECK(CheckTransactionSize(CTransaction(ok), 999, state));

    // Above 150 KB before the upgrade: invalid, as today.
    CMutableTransaction big = MakeTx(1, 72, 200000);
    BOOST_CHECK(Size(big) > MAX_STANDARD_TX_SIZE);
    BOOST_CHECK(!CheckTransactionSize(CTransaction(big), 999, state));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-txns-oversize");

    // The context-free check accepts it (the height rule lives in CheckTransactionSize).
    CValidationState s2;
    BOOST_CHECK(CheckTransaction(CTransaction(big), s2));
}

BOOST_AUTO_TEST_CASE(size_after_v55)
{
    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_V55_PQ, 1000);

    // 200 KB with one input: valid from the upgrade height.
    CMutableTransaction big = MakeTx(1, 72, 200000);
    CValidationState s1;
    BOOST_CHECK(CheckTransactionSize(CTransaction(big), 1000, s1));

    // Many small inputs (a consolidation): 1000 inputs, ~150 KB, valid.
    CMutableTransaction many = MakeTx(1000, 107, 0);
    BOOST_CHECK(Size(many) > MAX_STANDARD_TX_SIZE);
    CValidationState s2;
    BOOST_CHECK(CheckTransactionSize(CTransaction(many), 1000, s2));
    BOOST_CHECK(GetTxSighashCost(CTransaction(many)) <= MAX_TX_SIGHASH_COST_V55);

    // Above 1 MB: invalid.
    CMutableTransaction huge = MakeTx(1, 72, MAX_TX_SIZE_V55 + 10);
    CValidationState s3;
    BOOST_CHECK(!CheckTransactionSize(CTransaction(huge), 1000, s3));
    BOOST_CHECK_EQUAL(s3.GetRejectReason(), "bad-txns-oversize");
    CValidationState s4;
    BOOST_CHECK(!CheckTransaction(CTransaction(huge), s4));

    // Quadratic sighash work: 2000 inputs with empty scriptSigs and a 50 KB output
    // (~130 KB, under the size cap) costs 2000 x 130 KB = 2.6e8 > 1e8: invalid.
    CMutableTransaction heavy = MakeTx(2000, 0, 50000);
    BOOST_CHECK(Size(heavy) <= MAX_TX_SIZE_V55);
    BOOST_CHECK(GetTxSighashCost(CTransaction(heavy)) > MAX_TX_SIGHASH_COST_V55);
    CValidationState s5;
    BOOST_CHECK(!CheckTransactionSize(CTransaction(heavy), 1000, s5));
    BOOST_CHECK_EQUAL(s5.GetRejectReason(), "bad-txns-sighash-cost");
}

BOOST_AUTO_TEST_SUITE_END()
