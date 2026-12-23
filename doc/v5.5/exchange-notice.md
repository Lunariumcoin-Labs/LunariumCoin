# Notice to exchanges — LunariumCoin (XLN) v5.5 mandatory upgrade

**Subject:** LunariumCoin (XLN) v5.5 post-quantum hard fork at block 1,630,000 (≈ January 5, 2027)

Dear listing / wallet team,

LunariumCoin will activate its v5.5 network upgrade, a **mandatory hard fork**, at **block 1,630,000**. Every node, including your exchange wallet, must run **v5.5.0** before the dates below.

## Key dates (estimates, based on ~61 s per block)

| Event | Block | Estimated date (UTC) |
|---|---|---|
| Nodes older than v5.5 are disconnected | 1,628,560 | ≈ January 4, 2027, 15:00 |
| **v5.5 activation** | **1,630,000** | **≈ January 5, 2027, 15:00** |
| End of the migration window | 1,716,400 | ≈ March 7, 2027 |

Please upgrade **no later than December 31, 2026**. v5.5 runs normally on the current network before activation.

## What changes for an exchange

1. **New address type.** From block 1,630,000, payments can only go to the new post-quantum addresses, which start with **`Lq`** and are **53 characters** long.
   - Coins can no longer be sent to old `L...` addresses. Transactions that pay an old address are rejected by the network.
   - Before block 1,630,000, payments **to** `Lq` addresses are rejected. Do not use them before activation.
2. **Deposits.** After activation, generate new deposit addresses for every user with **`getnewpqaddress`**. Old deposit addresses can no longer receive coins.
   - From block 1,630,000, `getnewaddress` also returns an `Lq` address (same as `getnewpqaddress`). It then needs the wallet unlocked: an encrypted wallet must be unlocked, at least for staking only (`walletpassphrase "..." 0 true`), or the call returns an error asking for the passphrase.
3. **Withdrawals.** After activation, accept only `Lq` addresses. If your address check uses a pattern, add the `Lq` format (53 characters). The node's `validateaddress` already recognises it.
4. **Your own funds.** Coins on old addresses can still be spent until block 1,716,400, so move hot and cold wallet balances to `Lq` addresses during that window. **After block 1,716,400, coins left on old addresses can no longer be moved.**
5. **Transaction size and fees.** Post-quantum signatures are larger, so a transaction with many inputs is larger and its fee higher (the fee is charged by size). Consolidating many small inputs before activation helps.
6. **Network protocol and RPC.** The v5.5 protocol version is 70970 (v4 was 70960). `sendtoaddress`, `sendmany`, `listtransactions`, `gettransaction`, `getbalance` and `getblockcount` keep working; after activation, change from a send automatically goes to an `Lq` address. `getnewaddress` and `getnewpqaddress` both return `Lq` addresses after activation.

## Suggested timeline

- **Before December 31, 2026:** upgrade the node to v5.5.0, check that it syncs, and back up the wallet.
- **About 2 hours before block 1,630,000:** pause XLN deposits and withdrawals.
- **After block 1,630,000:** confirm the node is on the main chain (same block hash as the official explorer), generate the new `Lq` deposit addresses, update address validation, and re-open deposits and withdrawals.
- **Before March 7, 2027 (block 1,716,400):** move all exchange funds from old addresses to `Lq` addresses.

## Downloads

Official GitHub only: `https://github.com/Lunariumcoin-Labs/LunariumCoin/releases/tag/v5.5.0`

| File | SHA-256 |
|---|---|
| lunariumcoin-5.5.0-linux-ubuntu22.04-x86_64.tar.gz | `db8a1e66d2fb09a89d20040dfdc416bc77489ffb0caf5e77aed9149d11a0a693` |
| lunariumcoin-5.5.0-linux-ubuntu26.04-x86_64.tar.gz | `085ffae009e3e4d4824f7f66b4ca1f1be363a5907900fc40eba0bb1bcfe5b762` |

The node reports version **v5.5.0.0-b467437** (files rebuilt 2026-12-23; nodes from the earlier 08b3197 and 8328189 files stay compatible, but please update).

Official explorer for checking the chain: `https://explorerxln.com`

For questions, please contact us through our official Telegram group: https://t.me/+ctL9XBvKQW42ZGUx

Thank you,
LunariumCoin team
