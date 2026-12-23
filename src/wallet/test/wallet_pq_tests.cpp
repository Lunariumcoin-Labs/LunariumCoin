// Copyright (c) 2026 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// v5.5 wallet support for post-quantum ("Lq...") addresses.

#include "wallet/test/wallet_test_fixture.h"

#include "base58.h"
#include "blocksignature.h"
#include "chainparams.h"
#include "policy/policy.h"
#include "pqkey.h"
#include "pubkey.h"
#include "script/ismine.h"
#include "script/pq.h"
#include "script/sign.h"
#include "script/standard.h"
#include "utilstrencodings.h"
#include "wallet/wallet.h"

#include <boost/test/unit_test.hpp>

namespace {

struct WalletPQSetup : public WalletTestingSetup {
    ECCVerifyHandle verifyHandle;
};

std::vector<unsigned char> Seed(unsigned char b)
{
    return std::vector<unsigned char>(PQ_KEY_SEED_SIZE, b);
}

/** A transaction spending output 0 of a funding tx paying scriptPubKey. */
CMutableTransaction Spend(const uint256& prevHash, const CAmount& value)
{
    CMutableTransaction mtx;
    mtx.vin.resize(1);
    mtx.vin[0].prevout = COutPoint(prevHash, 0);
    mtx.vout.resize(1);
    mtx.vout[0].nValue = value - 1 * COIN;
    mtx.vout[0].scriptPubKey = CScript() << OP_TRUE;
    return mtx;
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(wallet_pq_tests, WalletPQSetup)

BOOST_AUTO_TEST_CASE(pq_key_derivation_and_secret)
{
    const std::vector<unsigned char> s = Seed(0x42);
    CPQKey a, b;
    BOOST_REQUIRE(a.Set(PQ_ALG_MLDSA44, s.data()));
    BOOST_REQUIRE(b.Set(PQ_ALG_MLDSA44, s.data()));
    BOOST_CHECK(a.GetPubKey() == b.GetPubKey());           // deterministic
    BOOST_CHECK_EQUAL(a.GetPubKey().pkPQ.size(), PQPubKeySize(PQ_ALG_MLDSA44));
    BOOST_CHECK(a.GetPubKey().pkEcdsa.IsCompressed());

    CPQKey v;
    BOOST_REQUIRE(v.Set(PQ_ALG_SLHDSA128S, s.data()));
    BOOST_CHECK(v.GetKeyHash() != a.GetKeyHash());          // alg is part of the derivation and hash
    BOOST_CHECK(!(v.GetPubKey().pkEcdsa == a.GetPubKey().pkEcdsa));

    // Secret text round trip ("Sq..."); a typo is caught by the checksum.
    const std::string secret = EncodePQSecret(a);
    BOOST_CHECK(secret.compare(0, 2, "Sq") == 0);
    BOOST_CHECK_EQUAL(secret.size(), 53U);
    CPQKey c;
    BOOST_REQUIRE(DecodePQSecret(secret, c));
    BOOST_CHECK(c.GetPubKey() == a.GetPubKey());
    std::string typo = secret;
    typo[10] = (typo[10] == 'z') ? 'y' : 'z';
    BOOST_CHECK(!DecodePQSecret(typo, c));
    BOOST_CHECK(!DecodePQSecret("Sq", c));
    // A secret is not an address and an address is not a secret.
    BOOST_CHECK(!IsValidDestination(DecodeDestination(secret)));
    BOOST_CHECK(!DecodePQSecret(EncodeDestination(CPQDestination(PQ_ALG_MLDSA44, a.GetKeyHash())), c));
}

BOOST_AUTO_TEST_CASE(pq_address_text)
{
    CPQKey k;
    BOOST_REQUIRE(k.Set(PQ_ALG_MLDSA44, Seed(7).data()));
    const CTxDestination dest = CPQDestination(PQ_ALG_MLDSA44, k.GetKeyHash());
    const std::string addr = EncodeDestination(dest);
    BOOST_CHECK(addr.compare(0, 2, "Lq") == 0);
    BOOST_CHECK_EQUAL(addr.size(), 53U);
    BOOST_CHECK(DecodeDestination(addr) == dest);

    // A typo is caught by the checksum.
    std::string typo = addr;
    typo[20] = (typo[20] == 'z') ? 'y' : 'z';
    BOOST_CHECK(!IsValidDestination(DecodeDestination(typo)));

    // Vault address also starts with "Lq"; unknown algorithms are not addresses.
    const CTxDestination vault = CPQDestination(PQ_ALG_SLHDSA128S, k.GetKeyHash());
    BOOST_CHECK(EncodeDestination(vault).compare(0, 2, "Lq") == 0);
    BOOST_CHECK(!(DecodeDestination(EncodeDestination(vault)) == dest));
    BOOST_CHECK(DecodeDestination(EncodeDestination(vault)) == vault);
    BOOST_CHECK(!IsValidDestination(DecodeDestination(EncodePQData(Params().PQAddressPrefix(), 3, k.GetKeyHash().begin(), 32))));
    // Testnet prefix ("Tq...") is not a mainnet address.
    const std::vector<unsigned char> testPrefix{0x29, 0x17};
    const std::string testAddr = EncodePQData(testPrefix, 1, k.GetKeyHash().begin(), 32);
    BOOST_CHECK(testAddr.compare(0, 2, "Tq") == 0);
    BOOST_CHECK(!IsValidDestination(DecodeDestination(testAddr)));

    // Every possible keyhash gives "Lq" (smallest and largest payloads).
    const std::vector<unsigned char> lo(32, 0x00), hi(32, 0xff);
    BOOST_CHECK(EncodePQData(Params().PQAddressPrefix(), 0, lo.data(), 32).compare(0, 2, "Lq") == 0);
    BOOST_CHECK(EncodePQData(Params().PQAddressPrefix(), 0xff, hi.data(), 32).compare(0, 2, "Lq") == 0);

    // Script <-> destination.
    const CScript script = GetScriptForDestination(dest);
    BOOST_CHECK(script == GetScriptForPQ(PQ_ALG_MLDSA44, k.GetKeyHash()));
    CTxDestination back;
    BOOST_REQUIRE(ExtractDestination(script, back));
    BOOST_CHECK(back == dest);

    // Legacy addresses still decode as before.
    const CTxDestination legacy = CKeyID(uint160(std::vector<unsigned char>(20, 0x11)));
    BOOST_CHECK(DecodeDestination(EncodeDestination(legacy)) == legacy);
}

BOOST_AUTO_TEST_CASE(pq_wallet_receive_sign_spend)
{
    LOCK2(cs_main, pwalletMain->cs_wallet);

    for (const unsigned char alg : {PQ_ALG_MLDSA44, PQ_ALG_SLHDSA128S}) {
        CTxDestination dest;
        BOOST_REQUIRE(pwalletMain->getNewPQAddress(dest, "pq", alg).result);
        const CPQDestination* pq = boost::get<CPQDestination>(&dest);
        BOOST_REQUIRE(pq);
        BOOST_CHECK_EQUAL(pq->alg, alg);
        BOOST_CHECK(pwalletMain->HavePQKey(pq->hash));
        BOOST_CHECK(pwalletMain->mapAddressBook.count(dest));

        const CScript spk = GetScriptForDestination(dest);
        BOOST_CHECK_EQUAL(IsMine(*pwalletMain, spk), ISMINE_SPENDABLE);

        // Hybrid signature made by the wallet verifies under the v5.5 rule.
        const CAmount value = 10 * COIN;
        CMutableTransaction mtx = Spend(uint256S("0x99"), value);
        BOOST_REQUIRE(SignSignature(*pwalletMain, spk, mtx, 0, value, SIGHASH_ALL));
        const CTransaction tx(mtx);
        ScriptError err;
        BOOST_CHECK(VerifyScript(mtx.vin[0].scriptSig, spk, STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_PQ,
                                 TransactionSignatureChecker(&tx, 0, value), &err));
        BOOST_CHECK_EQUAL(err, SCRIPT_ERR_OK);

        // Fee estimation: the dummy scriptSig is never smaller than the real one (at most the
        // 1-2 bytes of a shorter real DER signature larger).
        SignatureData dummy;
        BOOST_REQUIRE(ProduceSignature(DummySignatureCreator(pwalletMain), spk, dummy));
        BOOST_CHECK(dummy.scriptSig.size() >= mtx.vin[0].scriptSig.size());
        BOOST_CHECK(dummy.scriptSig.size() <= mtx.vin[0].scriptSig.size() + 2);

        // Message signing.
        const uint256 msg = uint256S("0xabcdef0123456789");
        CPQKey key;
        BOOST_REQUIRE(pwalletMain->GetPQKey(pq->hash, key));
        std::vector<unsigned char> blob;
        BOOST_REQUIRE(SignPQMessageHash(key, msg, blob));
        BOOST_CHECK(VerifyPQMessageHash(alg, pq->hash, msg, blob));
        BOOST_CHECK(!VerifyPQMessageHash(alg, pq->hash, uint256S("0xabcdef0123456788"), blob));
        BOOST_CHECK(!VerifyPQMessageHash(alg, uint256S("0x1234"), msg, blob));
    }

    // Someone else's post-quantum address is not ours.
    CPQKey other;
    BOOST_REQUIRE(other.Set(PQ_ALG_MLDSA44, Seed(0x77).data()));
    BOOST_CHECK_EQUAL(IsMine(*pwalletMain, other.GetPubKey().GetScript()), ISMINE_NO);
}

BOOST_AUTO_TEST_CASE(pq_coldstake_owner_and_staker)
{
    LOCK2(cs_main, pwalletMain->cs_wallet);
    CPQKey owner, staker;
    BOOST_REQUIRE(owner.Set(PQ_ALG_SLHDSA128S, Seed(0x51).data()));
    BOOST_REQUIRE(staker.Set(PQ_ALG_MLDSA44, Seed(0x52).data()));
    PQColdStakeKeys k;
    k.algStaker = PQ_ALG_MLDSA44;
    k.hashStaker = staker.GetKeyHash();
    k.algOwner = PQ_ALG_SLHDSA128S;
    k.hashOwner = owner.GetKeyHash();
    const CScript cold = GetScriptForPQColdStake(k);

    BOOST_CHECK_EQUAL(IsMine(*pwalletMain, cold), ISMINE_NO);
    BOOST_REQUIRE(pwalletMain->AddPQKey(staker));
    // The staker's wallet does not own the coins: it may only stake them.
    BOOST_CHECK_EQUAL(IsMine(*pwalletMain, cold), ISMINE_COLD);
    BOOST_CHECK_EQUAL(IsMine(*pwalletMain, cold) & ISMINE_ALL, ISMINE_NO);
    BOOST_REQUIRE(pwalletMain->AddPQKey(owner));
    BOOST_CHECK_EQUAL(IsMine(*pwalletMain, cold), ISMINE_SPENDABLE);

    // With both keys the owner key signs, so an ordinary payment is valid.
    const CAmount value = 5 * COIN;
    CMutableTransaction mtx = Spend(uint256S("0x98"), value);
    BOOST_REQUIRE(SignSignature(*pwalletMain, cold, mtx, 0, value, SIGHASH_ALL));
    PQScriptSig parsed;
    BOOST_REQUIRE(ParsePQScriptSig(mtx.vin[0].scriptSig, parsed));
    BOOST_CHECK(parsed.pkPQ == owner.GetPubKey().pkPQ);

    CTxDestination ownerDest;
    BOOST_REQUIRE(ExtractDestination(cold, ownerDest));
    BOOST_CHECK(ownerDest == CTxDestination(CPQDestination(PQ_ALG_SLHDSA128S, owner.GetKeyHash())));
}

BOOST_AUTO_TEST_CASE(pq_change_key_is_in_the_first_backup)
{
    // Every change goes to one key that exists since the first Lq address, so a backup made then covers it.
    LOCK2(cs_main, pwalletMain->cs_wallet);
    CTxDestination first;
    BOOST_REQUIRE(pwalletMain->getNewPQAddress(first, "first", PQ_ALG_MLDSA44).result);
    std::set<uint256> inBackup;
    pwalletMain->GetPQKeyHashes(inBackup);

    CScript change;
    BOOST_REQUIRE(pwalletMain->GetPQChangeScript(change));
    CTxDestination changeDest;
    BOOST_REQUIRE(ExtractDestination(change, changeDest));
    BOOST_CHECK(!(changeDest == first));
    BOOST_CHECK(inBackup.count(boost::get<CPQDestination>(changeDest).hash));
    BOOST_CHECK(pwalletMain->IsChange(CTxOut(COIN, change)));

    // The same key after more addresses and with the wallet encrypted and locked.
    CTxDestination other;
    BOOST_REQUIRE(pwalletMain->getNewPQAddress(other, "other", PQ_ALG_MLDSA44).result);
    CScript again;
    BOOST_REQUIRE(pwalletMain->GetPQChangeScript(again));
    BOOST_CHECK(again == change);
    BOOST_REQUIRE(pwalletMain->EncryptWallet(SecureString("correct horse")));
    BOOST_REQUIRE(pwalletMain->IsLocked());
    BOOST_REQUIRE(pwalletMain->GetPQChangeScript(again));
    BOOST_CHECK(again == change);
}

BOOST_AUTO_TEST_CASE(encrypted_wallet_with_only_pq_keys)
{
    // The passphrase is also checked through the post-quantum keys.
    LOCK2(cs_main, pwalletMain->cs_wallet);
    CTxDestination d;
    BOOST_REQUIRE(pwalletMain->getNewPQAddress(d, "only", PQ_ALG_MLDSA44).result);
    const SecureString pass("correct horse");
    BOOST_REQUIRE(pwalletMain->EncryptWallet(pass));
    BOOST_CHECK(pwalletMain->IsLocked());
    BOOST_CHECK(!pwalletMain->Unlock(SecureString("wrong")));
    BOOST_CHECK(pwalletMain->Unlock(pass));
    CPQKey k;
    BOOST_CHECK(pwalletMain->GetPQKey(boost::get<CPQDestination>(d).hash, k));
}

BOOST_AUTO_TEST_CASE(pq_keys_encrypted_wallet)
{
    LOCK2(cs_main, pwalletMain->cs_wallet);
    CKey legacyKey;
    legacyKey.MakeNewKey(true);
    BOOST_REQUIRE(pwalletMain->AddKeyPubKey(legacyKey, legacyKey.GetPubKey()));
    CTxDestination before;
    BOOST_REQUIRE(pwalletMain->getNewPQAddress(before, "before", PQ_ALG_MLDSA44).result);
    const uint256 hBefore = boost::get<CPQDestination>(before).hash;
    CPQKey kBefore;
    BOOST_REQUIRE(pwalletMain->GetPQKey(hBefore, kBefore));

    const SecureString pass("correct horse");
    BOOST_REQUIRE(pwalletMain->EncryptWallet(pass));
    BOOST_CHECK(pwalletMain->IsCrypted());
    BOOST_CHECK(pwalletMain->IsLocked());

    // Locked: the address is still ours, the secret is not readable, no new address.
    BOOST_CHECK(pwalletMain->HavePQKey(hBefore));
    BOOST_CHECK_EQUAL(IsMine(*pwalletMain, GetScriptForDestination(before)), ISMINE_SPENDABLE);
    CPQKey k;
    BOOST_CHECK(!pwalletMain->GetPQKey(hBefore, k));
    CTxDestination d;
    BOOST_CHECK(!pwalletMain->getNewPQAddress(d, "locked", PQ_ALG_MLDSA44).result);

    BOOST_CHECK(!pwalletMain->Unlock(SecureString("wrong")));
    BOOST_REQUIRE(pwalletMain->Unlock(pass));
    BOOST_REQUIRE(pwalletMain->GetPQKey(hBefore, k));
    BOOST_CHECK(k.GetPubKey() == kBefore.GetPubKey());       // the key encrypted on EncryptWallet
    BOOST_CHECK(EncodePQSecret(k) == EncodePQSecret(kBefore));

    CTxDestination after;
    BOOST_REQUIRE(pwalletMain->getNewPQAddress(after, "after", PQ_ALG_SLHDSA128S).result);
    BOOST_REQUIRE(pwalletMain->GetPQKey(boost::get<CPQDestination>(after).hash, k));
    BOOST_REQUIRE(pwalletMain->Lock());
    BOOST_CHECK(!pwalletMain->GetPQKey(boost::get<CPQDestination>(after).hash, k));
}

/** A proof-of-stake block whose coinstake spends and pays back to spk, signed by the wallet. */
static CBlock MakeWalletStakeBlock(const CScript& spk)
{
    const CAmount value = 100 * COIN;
    CMutableTransaction coinstake;
    coinstake.vin.resize(1);
    coinstake.vin[0].prevout = COutPoint(uint256S("0x97"), 0);
    coinstake.vout.resize(2);
    coinstake.vout[0].SetEmpty();
    coinstake.vout[1].nValue = value;
    coinstake.vout[1].scriptPubKey = spk;
    BOOST_REQUIRE(SignSignature(*pwalletMain, spk, coinstake, 0, value, SIGHASH_ALL));

    CMutableTransaction coinbase;
    coinbase.vin.resize(1);
    coinbase.vin[0].prevout.SetNull();
    coinbase.vout.resize(1);
    coinbase.vout[0].SetEmpty();

    CBlock block;
    block.nVersion = 7;
    block.nTime = 2000000000; // after every checkpoint, so the signature is really checked
    block.vtx.push_back(CTransaction(coinbase));
    block.vtx.push_back(CTransaction(coinstake));
    BOOST_REQUIRE(block.IsProofOfStake());
    return block;
}

BOOST_AUTO_TEST_CASE(pq_stake_block_signed_by_wallet)
{
    LOCK2(cs_main, pwalletMain->cs_wallet);

    // Staking from the wallet's own Lq address (both algorithms).
    for (const unsigned char alg : {PQ_ALG_MLDSA44, PQ_ALG_SLHDSA128S}) {
        CTxDestination dest;
        BOOST_REQUIRE(pwalletMain->getNewPQAddress(dest, "stake", alg).result);
        CBlock block = MakeWalletStakeBlock(GetScriptForDestination(dest));
        BOOST_REQUIRE(SignBlock(block, *pwalletMain));
        BOOST_CHECK_EQUAL(block.vchBlockSig[0], alg);
        BOOST_CHECK(CheckBlockSignature(block, true, true, true));
        BOOST_CHECK(!CheckBlockSignature(block, true, false, false)); // not before the v5.5 height
        block.nTime++;                                                 // a different block hash
        BOOST_CHECK(!CheckBlockSignature(block, true, true, true));
    }

    // Cold staking: a wallet holding only the staker key stakes the delegated coins.
    CPQKey owner, staker;
    BOOST_REQUIRE(owner.Set(PQ_ALG_MLDSA44, Seed(0x61).data()));
    BOOST_REQUIRE(staker.Set(PQ_ALG_MLDSA44, Seed(0x62).data()));
    PQColdStakeKeys k;
    k.algStaker = PQ_ALG_MLDSA44;
    k.hashStaker = staker.GetKeyHash();
    k.algOwner = PQ_ALG_MLDSA44;
    k.hashOwner = owner.GetKeyHash();
    const CScript cold = GetScriptForPQColdStake(k);
    BOOST_REQUIRE(pwalletMain->AddPQKey(staker));
    BOOST_CHECK_EQUAL(IsMine(*pwalletMain, cold), ISMINE_COLD);

    CBlock block = MakeWalletStakeBlock(cold);
    PQScriptSig in;
    BOOST_REQUIRE(ParsePQScriptSig(block.vtx[1].vin[0].scriptSig, in));
    BOOST_CHECK(in.pkPQ == staker.GetPubKey().pkPQ);
    BOOST_REQUIRE(SignBlock(block, *pwalletMain));
    BOOST_CHECK(CheckBlockSignature(block, true, true, true));

    // The staker key cannot move the coins anywhere else.
    CMutableTransaction steal = Spend(uint256S("0x96"), 5 * COIN);
    BOOST_CHECK(!SignSignature(*pwalletMain, cold, steal, 0, 5 * COIN, SIGHASH_ALL));
}

BOOST_AUTO_TEST_SUITE_END()
