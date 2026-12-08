// Copyright (c) 2026 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "blocksignature.h"
#include "crypto/pq/pqsig.h"
#include "key.h"
#include "main.h"
#include "masternode.h"
#include "consensus/validation.h"
#include "pubkey.h"
#include "policy/policy.h"
#include "primitives/transaction.h"
#include "script/interpreter.h"
#include "script/pq.h"
#include "script/script_error.h"
#include "script/standard.h"
#include "test/test_pivx.h"

#include <boost/test/unit_test.hpp>

/** BasicTestingSetup does not create the secp256k1 verification context. */
struct PQScriptTestingSetup : public BasicTestingSetup {
    ECCVerifyHandle verifyHandle;
};

BOOST_FIXTURE_TEST_SUITE(script_pq_tests, PQScriptTestingSetup)

namespace {

static const unsigned int PQ_FLAGS = SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_DERSIG | SCRIPT_VERIFY_PQ;
static const CAmount AMOUNT = 1000 * COIN;

struct PQWallet {
    unsigned char alg;
    CKey ecdsa;
    std::vector<unsigned char> pkEcdsa, pkPQ, skPQ;

    explicit PQWallet(unsigned char algIn, unsigned char seedByte) : alg(algIn)
    {
        ecdsa.MakeNewKey(true);
        const CPubKey pub = ecdsa.GetPubKey();
        pkEcdsa.assign(pub.begin(), pub.end());
        unsigned char seed[48];
        for (unsigned i = 0; i < sizeof(seed); i++) seed[i] = (unsigned char)(seedByte + i);
        if (alg == PQ_ALG_MLDSA44)
            BOOST_REQUIRE(pqsig::MLDSA44_KeyFromSeed(seed, pkPQ, skPQ));
        else
            BOOST_REQUIRE(pqsig::SLHDSA128s_KeyFromSeed(seed, pkPQ, skPQ));
    }

    CScript ScriptPubKey() const { return GetScriptForPQ(alg, PQKeyHash(alg, pkEcdsa, pkPQ)); }

    /** Hybrid-sign input nIn of tx (which spends ScriptPubKey()). */
    PQScriptSig Sign(const CMutableTransaction& mtx, unsigned int nIn, int nHashType = SIGHASH_ALL) const
    {
        return SignFor(mtx, nIn, ScriptPubKey(), nHashType);
    }

    /** Hybrid-sign input nIn of tx, which spends scriptCode. */
    PQScriptSig SignFor(const CMutableTransaction& mtx, unsigned int nIn, const CScript& scriptCode, int nHashType = SIGHASH_ALL) const
    {
        const CTransaction tx(mtx);
        const uint256 sighash = SignatureHash(scriptCode, tx, nIn, nHashType, AMOUNT, SIGVERSION_BASE);
        PQScriptSig s;
        BOOST_REQUIRE(ecdsa.Sign(sighash, s.sigEcdsa));
        s.sigEcdsa.push_back((unsigned char)nHashType);
        if (alg == PQ_ALG_MLDSA44)
            BOOST_REQUIRE(pqsig::MLDSA44_Sign(skPQ, sighash.begin(), sighash.size(), PQ_TX_CONTEXT, s.sigPQ));
        else
            BOOST_REQUIRE(pqsig::SLHDSA128s_Sign(skPQ, sighash.begin(), sighash.size(), PQ_TX_CONTEXT, s.sigPQ));
        s.sigPQ.push_back((unsigned char)nHashType);
        s.pkEcdsa = pkEcdsa;
        s.pkPQ = pkPQ;
        return s;
    }
};

CMutableTransaction SpendingTx()
{
    CMutableTransaction mtx;
    mtx.vin.resize(1);
    mtx.vin[0].prevout = COutPoint(uint256S("0x7a7a"), 0);
    mtx.vout.resize(1);
    mtx.vout[0].nValue = AMOUNT - 1 * COIN;
    mtx.vout[0].scriptPubKey = CScript() << OP_TRUE;
    return mtx;
}

ScriptError Verify(const CMutableTransaction& mtx, const CScript& scriptSig, const CScript& scriptPubKey, unsigned int flags = PQ_FLAGS)
{
    const CTransaction tx(mtx);
    ScriptError err;
    VerifyScript(scriptSig, scriptPubKey, flags, TransactionSignatureChecker(&tx, 0, AMOUNT), &err);
    return err;
}

} // namespace

BOOST_AUTO_TEST_CASE(pq_output_template)
{
    PQWallet w(PQ_ALG_MLDSA44, 1);
    const CScript spk = w.ScriptPubKey();
    BOOST_CHECK_EQUAL(spk.size(), 35U);
    BOOST_CHECK(spk[0] == OP_PQCHECK && spk[1] == OP_1);

    unsigned char alg;
    uint256 keyhash;
    BOOST_CHECK(MatchPayToPQ(spk, alg, keyhash));
    BOOST_CHECK_EQUAL(alg, PQ_ALG_MLDSA44);
    BOOST_CHECK(keyhash == PQKeyHash(w.alg, w.pkEcdsa, w.pkPQ));

    txnouttype type;
    std::vector<std::vector<unsigned char>> sol;
    BOOST_CHECK(Solver(spk, type, sol));
    BOOST_CHECK_EQUAL(type, TX_PQ);
    BOOST_CHECK(IsStandard(spk, type));

    // Unknown algorithm: recognised, but neither standard nor spendable.
    const CScript spk3 = GetScriptForPQ(3, keyhash);
    BOOST_CHECK(Solver(spk3, type, sol));
    BOOST_CHECK(!IsStandard(spk3, type));

    // Anything but the exact template is not a PQ output.
    CScript longer = spk;
    longer << OP_DROP;
    BOOST_CHECK(!MatchPayToPQ(longer, alg, keyhash));
}

BOOST_AUTO_TEST_CASE(pq_spend_mldsa44)
{
    PQWallet w(PQ_ALG_MLDSA44, 2);
    CMutableTransaction mtx = SpendingTx();
    PQScriptSig s = w.Sign(mtx, 0);
    const CScript spk = w.ScriptPubKey();

    BOOST_CHECK_EQUAL(Verify(mtx, BuildPQScriptSig(s), spk), SCRIPT_ERR_OK);

    // Before v5.5 (no SCRIPT_VERIFY_PQ) the large pushes are invalid, as on old nodes.
    BOOST_CHECK_EQUAL(Verify(mtx, BuildPQScriptSig(s), spk, PQ_FLAGS & ~SCRIPT_VERIFY_PQ), SCRIPT_ERR_PUSH_SIZE);

    // The transaction changed after signing.
    CMutableTransaction mtx2 = mtx;
    mtx2.vout[0].nValue -= 1;
    BOOST_CHECK_EQUAL(Verify(mtx2, BuildPQScriptSig(s), spk), SCRIPT_ERR_PQ_ECDSA_SIG);

    // Only the post-quantum signature is wrong: rejected.
    PQScriptSig bad = s;
    bad.sigPQ[100] ^= 1;
    BOOST_CHECK_EQUAL(Verify(mtx, BuildPQScriptSig(bad), spk), SCRIPT_ERR_PQ_SIG);

    // Only the ECDSA signature is wrong: rejected.
    bad = s;
    PQWallet other(PQ_ALG_MLDSA44, 2);
    const uint256 sighash = SignatureHash(spk, CTransaction(mtx), 0, SIGHASH_ALL, AMOUNT, SIGVERSION_BASE);
    BOOST_REQUIRE(other.ecdsa.Sign(sighash, bad.sigEcdsa));
    bad.sigEcdsa.push_back(SIGHASH_ALL);
    BOOST_CHECK_EQUAL(Verify(mtx, BuildPQScriptSig(bad), spk), SCRIPT_ERR_PQ_ECDSA_SIG);

    // Keys that are not the ones committed in the output.
    bad = s;
    bad.pkEcdsa = other.pkEcdsa;
    BOOST_CHECK_EQUAL(Verify(mtx, BuildPQScriptSig(bad), spk), SCRIPT_ERR_PQ_KEYHASH);

    // Different hash types on the two halves.
    bad = s;
    bad.sigPQ.back() = SIGHASH_NONE;
    BOOST_CHECK_EQUAL(Verify(mtx, BuildPQScriptSig(bad), spk), SCRIPT_ERR_PQ_HASHTYPE);

    // Truncated post-quantum signature.
    bad = s;
    bad.sigPQ.erase(bad.sigPQ.begin());
    BOOST_CHECK_EQUAL(Verify(mtx, BuildPQScriptSig(bad), spk), SCRIPT_ERR_PQ_SCRIPTSIG);

    // A fifth push, or a non-canonical push encoding: rejected (no malleability).
    CScript extra = BuildPQScriptSig(s);
    extra << OP_0;
    BOOST_CHECK_EQUAL(Verify(mtx, extra, spk), SCRIPT_ERR_PQ_SCRIPTSIG);
    CScript noncanon;
    noncanon.insert(noncanon.end(), OP_PUSHDATA1);
    noncanon.insert(noncanon.end(), (unsigned char)s.sigEcdsa.size());
    noncanon.insert(noncanon.end(), s.sigEcdsa.begin(), s.sigEcdsa.end());
    noncanon << s.pkEcdsa << s.sigPQ << s.pkPQ;
    BOOST_CHECK_EQUAL(Verify(mtx, noncanon, spk), SCRIPT_ERR_PQ_SCRIPTSIG);

    // A signature made for another context (e.g. a spork) is not a transaction signature.
    bad = s;
    BOOST_REQUIRE(pqsig::MLDSA44_Sign(w.skPQ, sighash.begin(), sighash.size(), "XLN/spork/v1", bad.sigPQ));
    bad.sigPQ.push_back(SIGHASH_ALL);
    BOOST_CHECK_EQUAL(Verify(mtx, BuildPQScriptSig(bad), spk), SCRIPT_ERR_PQ_SIG);
}

BOOST_AUTO_TEST_CASE(pq_spend_slhdsa_vault)
{
    PQWallet w(PQ_ALG_SLHDSA128S, 3);
    CMutableTransaction mtx = SpendingTx();
    const PQScriptSig s = w.Sign(mtx, 0, SIGHASH_ALL | SIGHASH_ANYONECANPAY);
    const CScript scriptSig = BuildPQScriptSig(s);
    BOOST_CHECK(scriptSig.size() <= MAX_STANDARD_PQ_SCRIPTSIG_SIZE);
    BOOST_CHECK(scriptSig.size() <= (unsigned int)MAX_SCRIPT_SIZE);
    BOOST_CHECK_EQUAL(Verify(mtx, scriptSig, w.ScriptPubKey()), SCRIPT_ERR_OK);

    // An ML-DSA key cannot spend an SLH-DSA vault output, even with valid signatures.
    PQWallet ml(PQ_ALG_MLDSA44, 3);
    const PQScriptSig s2 = ml.Sign(mtx, 0);
    BOOST_CHECK_EQUAL(Verify(mtx, BuildPQScriptSig(s2), w.ScriptPubKey()), SCRIPT_ERR_PQ_SCRIPTSIG);
}

BOOST_AUTO_TEST_CASE(pq_unknown_algorithm_unspendable)
{
    PQWallet w(PQ_ALG_MLDSA44, 4);
    CMutableTransaction mtx = SpendingTx();
    const PQScriptSig s = w.Sign(mtx, 0);
    const CScript spk3 = GetScriptForPQ(3, PQKeyHash(3, w.pkEcdsa, w.pkPQ));
    BOOST_CHECK_EQUAL(Verify(mtx, BuildPQScriptSig(s), spk3), SCRIPT_ERR_PQ_ALGORITHM);
}

static CBlock MakePQStakeBlock(const PQWallet& w)
{
    CBlock block;
    block.nVersion = 7;
    block.nTime = 2000000000; // after every checkpoint, so the signature is really checked
    CMutableTransaction coinbase;
    coinbase.vin.resize(1);
    coinbase.vin[0].prevout.SetNull();
    coinbase.vout.resize(1);
    coinbase.vout[0].SetEmpty();
    CMutableTransaction coinstake = SpendingTx();
    coinstake.vout.resize(2);
    coinstake.vout[0].SetEmpty();
    coinstake.vout[1].nValue = AMOUNT;
    coinstake.vout[1].scriptPubKey = w.ScriptPubKey();
    coinstake.vin[0].scriptSig = BuildPQScriptSig(w.Sign(coinstake, 0));
    block.vtx.push_back(CTransaction(coinbase));
    block.vtx.push_back(CTransaction(coinstake));
    return block;
}

BOOST_AUTO_TEST_CASE(pq_block_signature)
{
    for (unsigned char alg : {PQ_ALG_MLDSA44, PQ_ALG_SLHDSA128S}) {
        PQWallet w(alg, 5);
        CBlock block = MakePQStakeBlock(w);
        BOOST_REQUIRE(block.IsProofOfStake());
        BOOST_REQUIRE(SignBlockPQ(block, alg, w.ecdsa, w.skPQ));

        BOOST_CHECK(CheckBlockSignature(block, true, true, false));
        BOOST_CHECK(CheckBlockSignature(block, true, true, true));
        // Not before the v5.5 height.
        BOOST_CHECK(!CheckBlockSignature(block, true, false, false));

        // Tampered post-quantum half, tampered ECDSA half, truncated.
        CBlock bad = block;
        bad.vchBlockSig.back() ^= 1;
        BOOST_CHECK(!CheckBlockSignature(bad, true, true, false));
        bad = block;
        bad.vchBlockSig[5] ^= 1;
        BOOST_CHECK(!CheckBlockSignature(bad, true, true, false));
        bad = block;
        bad.vchBlockSig.pop_back();
        BOOST_CHECK(!CheckBlockSignature(bad, true, true, false));

        // A block signed by another staker's keys.
        PQWallet other(alg, 6);
        bad = block;
        BOOST_REQUIRE(SignBlockPQ(bad, alg, other.ecdsa, other.skPQ));
        BOOST_CHECK(!CheckBlockSignature(bad, true, true, false));

        // A transaction-context signature cannot stand in for the block signature.
        bad = block;
        const uint256 hash = bad.GetHash();
        std::vector<unsigned char> sigE, sigPQ;
        BOOST_REQUIRE(w.ecdsa.Sign(hash, sigE));
        if (alg == PQ_ALG_MLDSA44)
            BOOST_REQUIRE(pqsig::MLDSA44_Sign(w.skPQ, hash.begin(), hash.size(), PQ_TX_CONTEXT, sigPQ));
        else
            BOOST_REQUIRE(pqsig::SLHDSA128s_Sign(w.skPQ, hash.begin(), hash.size(), PQ_TX_CONTEXT, sigPQ));
        bad.vchBlockSig = {alg, (unsigned char)sigE.size()};
        bad.vchBlockSig.insert(bad.vchBlockSig.end(), sigE.begin(), sigE.end());
        bad.vchBlockSig.insert(bad.vchBlockSig.end(), sigPQ.begin(), sigPQ.end());
        BOOST_CHECK(!CheckBlockSignature(bad, true, true, false));
    }

    // After the strict height a legacy (P2PKH) stake block is refused even if well signed.
    CKey key;
    key.MakeNewKey(true);
    CBlock legacy;
    legacy.nTime = 2000000000;
    CMutableTransaction coinbase;
    coinbase.vin.resize(1);
    coinbase.vin[0].prevout.SetNull();
    coinbase.vout.resize(1);
    coinbase.vout[0].SetEmpty();
    CMutableTransaction coinstake = SpendingTx();
    coinstake.vout.resize(2);
    coinstake.vout[0].SetEmpty();
    coinstake.vout[1].nValue = AMOUNT;
    coinstake.vout[1].scriptPubKey = CScript() << ToByteVector(key.GetPubKey()) << OP_CHECKSIG;
    legacy.vtx.push_back(CTransaction(coinbase));
    legacy.vtx.push_back(CTransaction(coinstake));
    BOOST_REQUIRE(SignBlockWithKey(legacy, key));
    BOOST_CHECK(CheckBlockSignature(legacy, true, true, false));
    BOOST_CHECK(!CheckBlockSignature(legacy, true, true, true));
}


// ---------------------------------------------------------------------------
// v5.5 post-quantum cold staking (spec 6b)
// ---------------------------------------------------------------------------

static CScript ColdScript(const PQWallet& staker, const PQWallet& owner)
{
    PQColdStakeKeys k;
    k.algStaker = staker.alg;
    k.hashStaker = PQKeyHash(staker.alg, staker.pkEcdsa, staker.pkPQ);
    k.algOwner = owner.alg;
    k.hashOwner = PQKeyHash(owner.alg, owner.pkEcdsa, owner.pkPQ);
    return GetScriptForPQColdStake(k);
}

/** Coinstake spending a cold output: [marker, cold restake, (optional) last output]. */
static CMutableTransaction ColdCoinstake(const CScript& cold, const CScript* last = nullptr, CAmount nLast = 0)
{
    CMutableTransaction mtx = SpendingTx();
    mtx.vout.resize(2);
    mtx.vout[0].SetEmpty();
    mtx.vout[1].nValue = AMOUNT;
    mtx.vout[1].scriptPubKey = cold;
    if (last) {
        mtx.vout.emplace_back(nLast, *last);
    }
    return mtx;
}

BOOST_AUTO_TEST_CASE(pq_coldstake_template)
{
    PQWallet staker(PQ_ALG_MLDSA44, 20), owner(PQ_ALG_SLHDSA128S, 21);
    const CScript cold = ColdScript(staker, owner);
    BOOST_CHECK_EQUAL(cold.size(), 69U);
    BOOST_CHECK(cold[0] == OP_PQCOLDSTAKE && cold[1] == OP_1 && cold[35] == OP_2);

    PQColdStakeKeys k;
    BOOST_CHECK(MatchPayToPQColdStake(cold, k));
    BOOST_CHECK(k.algStaker == PQ_ALG_MLDSA44 && k.algOwner == PQ_ALG_SLHDSA128S);
    BOOST_CHECK(k.hashOwner == PQKeyHash(owner.alg, owner.pkEcdsa, owner.pkPQ));

    txnouttype type;
    std::vector<std::vector<unsigned char>> sol;
    BOOST_CHECK(Solver(cold, type, sol));
    BOOST_CHECK_EQUAL(type, TX_PQ_COLDSTAKE);
    BOOST_CHECK(IsStandard(cold, type));
    BOOST_CHECK(!MatchPayToPQColdStake(staker.ScriptPubKey(), k));

    // Unknown algorithm in either slot: not standard, and unspendable.
    PQColdStakeKeys k3 = k;
    k3.algOwner = 3;
    const CScript cold3 = GetScriptForPQColdStake(k3);
    BOOST_CHECK(Solver(cold3, type, sol));
    BOOST_CHECK(!IsStandard(cold3, type));
    CMutableTransaction mtx = SpendingTx();
    BOOST_CHECK_EQUAL(Verify(mtx, BuildPQScriptSig(staker.SignFor(mtx, 0, cold3)), cold3), SCRIPT_ERR_PQ_ALGORITHM);
}

BOOST_AUTO_TEST_CASE(pq_coldstake_owner_spends_freely)
{
    PQWallet staker(PQ_ALG_MLDSA44, 22), owner(PQ_ALG_MLDSA44, 23);
    const CScript cold = ColdScript(staker, owner);
    CMutableTransaction mtx = SpendingTx(); // an ordinary payment to OP_TRUE
    BOOST_CHECK_EQUAL(Verify(mtx, BuildPQScriptSig(owner.SignFor(mtx, 0, cold)), cold), SCRIPT_ERR_OK);
    // A stranger's keys: rejected.
    PQWallet other(PQ_ALG_MLDSA44, 24);
    BOOST_CHECK_EQUAL(Verify(mtx, BuildPQScriptSig(other.SignFor(mtx, 0, cold)), cold), SCRIPT_ERR_PQ_KEYHASH);
}

BOOST_AUTO_TEST_CASE(pq_coldstake_staker_rules)
{
    PQWallet staker(PQ_ALG_MLDSA44, 25), owner(PQ_ALG_SLHDSA128S, 26);
    const CScript cold = ColdScript(staker, owner);
    const CScript mine = staker.ScriptPubKey();

    // Outside a coinstake the staker cannot spend.
    CMutableTransaction pay = SpendingTx();
    BOOST_CHECK_EQUAL(Verify(pay, BuildPQScriptSig(staker.SignFor(pay, 0, cold)), cold), SCRIPT_ERR_PQ_COLDSTAKE);

    // A coinstake that restakes to the same script: valid (with or without a last free output).
    CMutableTransaction cs = ColdCoinstake(cold);
    BOOST_CHECK_EQUAL(Verify(cs, BuildPQScriptSig(staker.SignFor(cs, 0, cold)), cold), SCRIPT_ERR_OK);
    CMutableTransaction cs3 = ColdCoinstake(cold, &mine, 1 * COIN);
    BOOST_CHECK_EQUAL(Verify(cs3, BuildPQScriptSig(staker.SignFor(cs3, 0, cold)), cold), SCRIPT_ERR_OK);

    // vout[1] to the staker's own address: rejected.
    CMutableTransaction steal = ColdCoinstake(mine);
    BOOST_CHECK_EQUAL(Verify(steal, BuildPQScriptSig(staker.SignFor(steal, 0, cold)), cold), SCRIPT_ERR_PQ_COLDSTAKE);

    // A middle output elsewhere: rejected.
    CMutableTransaction mid = ColdCoinstake(cold, &mine, 1 * COIN);
    mid.vout.emplace_back(1 * COIN, cold);
    BOOST_CHECK_EQUAL(Verify(mid, BuildPQScriptSig(staker.SignFor(mid, 0, cold)), cold), SCRIPT_ERR_PQ_COLDSTAKE);

    // The legacy (PIVX 4) flaw: with only two outputs the restake output is never free.
    CMutableTransaction two = ColdCoinstake(mine);
    BOOST_CHECK(!CTransaction(two).CheckColdStakePQ(cold));
}

BOOST_AUTO_TEST_CASE(pq_coldstake_coinstake_values)
{
    PQWallet staker(PQ_ALG_MLDSA44, 27), owner(PQ_ALG_MLDSA44, 28);
    const CScript cold = ColdScript(staker, owner);
    const CScript mine = staker.ScriptPubKey();
    const int nHeight = 1300000;
    const CAmount nReward = CMasternode::GetBlockValue(nHeight);
    const CAmount nMN = CMasternode::GetMasternodePayment(nHeight);
    const CAmount nIn = AMOUNT;

    // Honest: coins + staker's reward restaked, masternode paid in the last output.
    CMutableTransaction ok = ColdCoinstake(cold, &mine, nMN);
    ok.vout[1].nValue = nIn + nReward - nMN;
    CValidationState s1;
    BOOST_CHECK(CheckPQColdStakeCoinstake(CTransaction(ok), nIn, nHeight, s1));

    // No masternode output: everything restaked.
    CMutableTransaction all = ColdCoinstake(cold);
    all.vout[1].nValue = nIn + nReward;
    CValidationState s2;
    BOOST_CHECK(CheckPQColdStakeCoinstake(CTransaction(all), nIn, nHeight, s2));

    // The free output takes more than the masternode payment: rejected.
    CMutableTransaction greedy = ColdCoinstake(cold, &mine, nMN + 1);
    greedy.vout[1].nValue = nIn + nReward - nMN - 1;
    CValidationState s3;
    BOOST_CHECK(!CheckPQColdStakeCoinstake(CTransaction(greedy), nIn, nHeight, s3));
    BOOST_CHECK_EQUAL(s3.GetRejectReason(), "bad-cs-pqcold-free");

    // Restaking less than coins + staker's reward: rejected.
    CMutableTransaction shrink = ColdCoinstake(cold, &mine, nMN);
    shrink.vout[1].nValue = nIn - 1 * COIN;
    CValidationState s4;
    BOOST_CHECK(!CheckPQColdStakeCoinstake(CTransaction(shrink), nIn, nHeight, s4));
    BOOST_CHECK_EQUAL(s4.GetRejectReason(), "bad-cs-pqcold-amount");

    // A middle output elsewhere: rejected.
    CMutableTransaction mid = ColdCoinstake(cold, &mine, 1);
    mid.vout.emplace_back(nMN, mine);
    CValidationState s5;
    BOOST_CHECK(!CheckPQColdStakeCoinstake(CTransaction(mid), nIn, nHeight, s5));
    BOOST_CHECK_EQUAL(s5.GetRejectReason(), "bad-cs-pqcold-output");

    // Not a cold restake (vout[1] elsewhere): the rule does not apply.
    CMutableTransaction normal = ColdCoinstake(mine);
    CValidationState s6;
    BOOST_CHECK(CheckPQColdStakeCoinstake(CTransaction(normal), nIn, nHeight, s6));
}

BOOST_AUTO_TEST_CASE(pq_coldstake_block_signature)
{
    PQWallet staker(PQ_ALG_MLDSA44, 29), owner(PQ_ALG_SLHDSA128S, 30);
    const CScript cold = ColdScript(staker, owner);
    CBlock block;
    block.nVersion = 7;
    block.nTime = 2000000000;
    CMutableTransaction coinbase;
    coinbase.vin.resize(1);
    coinbase.vin[0].prevout.SetNull();
    coinbase.vout.resize(1);
    coinbase.vout[0].SetEmpty();
    CMutableTransaction cs = ColdCoinstake(cold);
    cs.vin[0].scriptSig = BuildPQScriptSig(staker.SignFor(cs, 0, cold));
    block.vtx.push_back(CTransaction(coinbase));
    block.vtx.push_back(CTransaction(cs));

    BOOST_REQUIRE(SignBlockPQ(block, staker.alg, staker.ecdsa, staker.skPQ));
    BOOST_CHECK(CheckBlockSignature(block, true, true, false));
    BOOST_CHECK(CheckBlockSignature(block, true, true, true));
    BOOST_CHECK(!CheckBlockSignature(block, true, false, false));

    // Signed by keys that are not the ones revealed in the coinstake input.
    CBlock bad = block;
    BOOST_REQUIRE(SignBlockPQ(bad, owner.alg, owner.ecdsa, owner.skPQ));
    BOOST_CHECK(!CheckBlockSignature(bad, true, true, false));
}

BOOST_AUTO_TEST_SUITE_END()
