<p align="center"><img src="assets/logo.png" width="140" alt="LunariumCoin logo"/></p>

<p align="center">
  <a href="https://galaxia.lunariumcoin.com/?coin=xln"><img src="https://img.shields.io/badge/dynamic/json?url=https%3A%2F%2Fgalaxia.lunariumcoin.com%2Fapi%2Fv1%2Fcoins%2Fxln&query=%24.data.market_cap_usd&prefix=%24&label=market%20cap&color=1f6feb&cacheSeconds=1800" alt="XLN market cap (live)"/></a>
  <a href="https://galaxia.lunariumcoin.com/?coin=xln"><img src="https://img.shields.io/badge/dynamic/json?url=https%3A%2F%2Fgalaxia.lunariumcoin.com%2Fapi%2Fv1%2Fcoins%2Fxln&query=%24.data.price_usd&prefix=%24&label=price&color=1f6feb&cacheSeconds=1800" alt="XLN price (live)"/></a>
  <a href="https://galaxia.lunariumcoin.com/?coin=xln"><img src="https://img.shields.io/badge/dynamic/json?url=https%3A%2F%2Fgalaxia.lunariumcoin.com%2Fapi%2Fv1%2Fcoins%2Fxln&query=%24.data.supply_display&suffix=%20XLN&label=circulating%20supply&color=1f6feb&cacheSeconds=1800" alt="XLN circulating supply (live)"/></a>
  <br/><sub>Live data from the <a href="https://galaxia.lunariumcoin.com/?coin=xln">GaláxiaLunarium</a> aggregator</sub>
</p>

LunariumCoin wallet repository 
=====================================

Windows — recommended: use the installer (see [Releases](https://github.com/Lunariumcoin-Labs/LunariumCoin/releases)).

> **Current version: v5.5.0 (post-quantum upgrade).** This `main` branch holds the v5.5.0 source code.
> The exact code of each published build is under [Tags](https://github.com/Lunariumcoin-Labs/LunariumCoin/tags) (`v5.5.0` = commit `08b3197`). The v5.5.0 release files were rebuilt on 2026-12-23, same version, from commit `b467437` (wallet RPC fixes for Lq addresses, refreshed seeds, clean shutdown, no peer bans at the upgrade heights, one post-quantum change key). Consensus rules are unchanged.

### Coin Specs

• PoW Algorithm: Scrypt  
• Premine: 51,000,000 XLN (block 1)  
• Supply mint: 47,000,000 XLN (block 1,275,000) — see [Supply distribution](#supply-distribution)
• PoW Blocks: 1 - 250  
• PoS Blocks: Starting from 251  
• Block Time: 60 Seconds    
• Maturity: 60 Confirmations  
• Prefix: XLN addresses start with the capital letter "L" (before block 1,280,000 the same addresses were shown starting with "X")   
• Ports: 13990 (p2p) / 13980 (rpc)    
• Explorer [explorerxln.com](https://explorerxln.com/)
• Website [lunariumcoin.com](https://lunariumcoin.com/)

### Supply distribution

Besides block rewards, the consensus code creates coins at exactly two heights. Both are fixed in the source and can be checked by anyone on the explorer:

| Block     | Amount         | Recipient                            | Purpose                                   | Source code |
| --------- | -------------- | ------------------------------------ | ----------------------------------------- | ----------- |
| 1         | 51,000,000 XLN | premine                              | Initial premine (2018)                    | `CMasternode::GetBlockValue` in `src/masternode.cpp` |
| 1,275,000 | 47,000,000 XLN | `LRdqugAgypEzDVyp1cJ86bwDrNW12BDefT` | Dividend payments and exchange listings   | `nXLNCoinSupply` / `nXLNCoinSupplyMintHeight` in `src/chainparams.cpp` |

No other height mints extra coins: every other block can only create the block reward in the table below, which every node checks when it connects a block.

Current circulating supply (live): see the badge above or [explorerxln.com](https://explorerxln.com/).

### Post-quantum upgrade (v5.5)

v5.5.0 is a network upgrade (hard fork) that adds post-quantum signatures to XLN. Every node must run v5.5.0 before the activation height.

• Activation: block **1,630,000** (about January 5, 2027)  
• Strict phase: block **1,716,400** (about March 7, 2027) — coins still on old **L...** addresses can no longer be spent; staking and masternode signatures must be post-quantum  
• New address type: **Lq...** (hybrid ECDSA + post-quantum signature)  
• Algorithms (NIST standards):  
  – **ML-DSA-44** (FIPS 204) — "standard" Lq addresses, small and fast  
  – **SLH-DSA-SHA2-128s** (FIPS 205) — "vault" Lq addresses for long-term storage, and network spork messages  
• Post-quantum cold staking and masternodes  
• Code: `src/crypto/pq/` (ML-DSA-44 and SLH-DSA implementations, `pqsig.cpp`), tests in `src/wallet/test/wallet_pq_tests.cpp`  
• New RPC commands: `getnewpqaddress`, `signmessagepq`, `verifymessagepq`, `delegatestakepq`, `undelegatestakepq`, `listcoldutxospq`

**Move your coins to an Lq... address before block 1,716,400.** From block 1,630,000 coins can only be sent to Lq addresses (coins on old L addresses can still be spent, which is how they move). From block 1,716,400 coins left on old L addresses can no longer be spent. Masternodes must be rebuilt with an Lq collateral to keep receiving rewards after block 1,630,000.

### Rewards Breakdown

Masternode reward share is 75% of the block reward (staker share 25%) for all blocks after height 250.

---
| Block       | Collateral | Block Reward | MN Reward | Staker Reward | Notes    |
| ----------- | ---------- | ------------- | --------- | -------------- | -------- |
| 0           | \-         | 50            | \-        | \-             | Genesis  |
| 1           | \-         | 51,000,000    | \-        | \-             | Premine  |
| 2           | 250,000    | 1             | 0         | 1              | PoW      |
| 14,401      | 250,000    | 12            | 9         | 3              |          |
| 340,001     | 300,000    | 12            | 9         | 3              |          |
| 621,702     | 1,000,000  | 10            | 7.5       | 2.5            |          |
| 2,724,102   | 1,000,000  | 5             | 3.75      | 1.25           |          |
| 4,826,502   | 1,000,000  | 2             | 1.5       | 0.5            |          |
| 6,928,902   | 1,000,000  | 1             | 0.75      | 0.25           |          |
---

Masternode collateral is currently **1,000,000 XLN** (in effect since block 621,702).

### Blockchain Bootstrap

To skip syncing from scratch, download the bootstrap and extract `blocks/`,
`chainstate/` and `sporks/` into your data directory (`%APPDATA%\LunariumCoin`
on Windows, `~/.lunariumcoin` on Linux):

[mundolunariumcoin.explorerxln.com/bootstrap/bootstrap-latest.tar.gz](https://mundolunariumcoin.explorerxln.com/bootstrap/bootstrap-latest.tar.gz)

The Windows installer (see [Releases](https://github.com/Lunariumcoin-Labs/LunariumCoin/releases)) can do this automatically during setup.

### Media Coverage

Third-party coverage of Lunarium Coin. Entries marked *sponsored* are paid placements.

- Chainquiry (sponsored): [Project listing](https://chainquiry.com/projects/lunarium-coin/) · [Research article](https://chainquiry.com/insights/what-is-lunarium-coin/) · [Medium feature](https://medium.com/@chainquiry/lunarium-coin-xln-why-this-2018-blockchain-is-still-building-a2abc3f4c120)

### Core Team

• Lunarium Coin XLN  
• Core_XLN

### License

LunariumCoin Core is released under the [MIT license](COPYING), like the Bitcoin, Dash and PIVX code it builds on.
