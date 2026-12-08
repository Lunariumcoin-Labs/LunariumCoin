// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2015 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2021-2022 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_CHAINPARAMS_H
#define BITCOIN_CHAINPARAMS_H

#include "chainparamsbase.h"
#include "checkpoints.h"
#include "consensus/params.h"
#include "primitives/block.h"
#include "protocol.h"
#include "uint256.h"

#include <vector>
#include <map>

struct CDNSSeedData {
    std::string name, host;
    bool supportsServiceBitsFiltering;
    CDNSSeedData(const std::string& strName, const std::string& strHost, bool supportsServiceBitsFilteringIn = false) : name(strName), host(strHost), supportsServiceBitsFiltering(supportsServiceBitsFilteringIn) {}
};

struct SeedSpec6 {
    uint8_t addr[16];
    uint16_t port;
};

/**
 * CChainParams defines various tweakable parameters of a given instance of the
 * LunariumCoin system. There are three: the main network on which people trade goods
 * and services, the public test network which gets reset from time to time and
 * a regression test mode which is intended for private networks only. It has
 * minimal difficulty to ensure that blocks can be found instantly.
 */
class CChainParams
{
public:
    enum Base58Type {
        PUBKEY_ADDRESS,
        SCRIPT_ADDRESS,
        SECRET_KEY,     // BIP16
        EXT_PUBLIC_KEY, // BIP32
        EXT_SECRET_KEY, // BIP32
        EXT_COIN_TYPE,  // BIP44

        MAX_BASE58_TYPES
    };

    const Consensus::Params& GetConsensus() const { return consensus; }
    const CMessageHeader::MessageStartChars& MessageStart() const { return pchMessageStart; }
    int GetDefaultPort() const { return nDefaultPort; }

    const CBlock& GenesisBlock() const { return genesis; }

    /** Make miner wait to have peers to avoid wasting work */
    bool MiningRequiresPeers() const { return !IsRegTestNet(); }
    /** Headers first syncing is disabled */
    bool HeadersFirstSyncingActive() const { return false; };
    /** Default value for -checkmempool and -checkblockindex argument */
    bool DefaultConsistencyChecks() const { return IsRegTestNet(); }

    /** Return the BIP70 network string (main, test or regtest) */
    std::string NetworkIDString() const { return strNetworkID; }
    /** v5.5: 2-byte Base58Check prefixes of post-quantum addresses and exported secrets
     *  (payload alg + 32 bytes, 53 characters). Mainnet: addresses "Lq...", secrets "Sq...";
     *  testnet and regtest: "Tq..." and "Uq...". No legacy L address starts with "Lq". */
    std::vector<unsigned char> PQAddressPrefix() const
    {
        return strNetworkID == "main" ? std::vector<unsigned char>{0x1e, 0x5f} : std::vector<unsigned char>{0x29, 0x17};
    }
    std::vector<unsigned char> PQSecretPrefix() const
    {
        return strNetworkID == "main" ? std::vector<unsigned char>{0x27, 0x8f} : std::vector<unsigned char>{0x2a, 0x9f};
    }
    const std::vector<CDNSSeedData>& DNSSeeds() const { return vSeeds; }
    const std::vector<unsigned char>& Base58Prefix(Base58Type type) const { return base58Prefixes[type]; }
    /** Second pubkey/script prefix (e.g. 'L' addresses); always initialized; decode accepts both when they differ. */
    const std::vector<unsigned char>& Base58PrefixV2(Base58Type type) const { return base58PrefixesV2[type]; }
    /** Height from which EncodeDestination uses V2 for P2PKH/P2SH (-1 = never, always legacy prefix for display). */
    int AddressPrefixV2ActivationHeight() const { return nAddressPrefixV2ActivationHeight; }
    /** P2PKH/P2SH base58 version bytes for encoding at chain height nHeight (use < 0 before IBD tip exists = legacy only). */
    const std::vector<unsigned char>& Base58PrefixForAddressEncoding(Base58Type type, int nHeight) const;
    const std::vector<SeedSpec6>& FixedSeeds() const { return vFixedSeeds; }
    virtual const Checkpoints::CCheckpointData& Checkpoints() const = 0;

    CBaseChainParams::Network NetworkID() const { return networkID; }
    bool IsRegTestNet() const { return NetworkID() == CBaseChainParams::REGTEST; }


protected:
    CChainParams() : nAddressPrefixV2ActivationHeight(-1) {}

    CBaseChainParams::Network networkID;
    std::string strNetworkID;
    CBlock genesis;
    Consensus::Params consensus;
    CMessageHeader::MessageStartChars pchMessageStart;
    int nDefaultPort;
    std::vector<CDNSSeedData> vSeeds;
    std::vector<unsigned char> base58Prefixes[MAX_BASE58_TYPES];
    std::vector<unsigned char> base58PrefixesV2[MAX_BASE58_TYPES];
    /** First height at which new default address encoding (base58PrefixesV2) is used; -1 disables. */
    int nAddressPrefixV2ActivationHeight;
    std::vector<SeedSpec6> vFixedSeeds;
};

/**
 * Return the currently selected parameters. This won't change after app startup
 * outside of the unit tests.
 */
const CChainParams& Params();

/** Return parameters for the given network. */
CChainParams& Params(CBaseChainParams::Network network);

/** Sets the params returned by Params() to those for the given network. */
void SelectParams(CBaseChainParams::Network network);

/**
 * Looks for -regtest or -testnet and then calls SelectParams as appropriate.
 * Returns false if an invalid combination is given.
 */
bool SelectParamsFromCommandLine();

/**
 * Allows modifying the network upgrade regtest parameters.
 */
void UpdateNetworkUpgradeParameters(Consensus::UpgradeIndex idx, int nActivationHeight);

#endif // BITCOIN_CHAINPARAMS_H
