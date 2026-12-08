// Copyright (c) 2026 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "blocksignature.h"
#include "crypto/pq/pqsig.h"
#include "key.h"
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
        const CTransaction tx(mtx);
        const uint256 sighash = SignatureHash(ScriptPubKey(), tx, nIn, nHashType, AMOUNT, SIGVERSION_BASE);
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

BOOST_AUTO_TEST_SUITE_END()
