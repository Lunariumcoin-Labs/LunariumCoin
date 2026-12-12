# Masternode owner guide — v5.5 (post-quantum) upgrade

**Dates (estimates, they depend on block times):**
- Older wallets and nodes are disconnected: block 1,628,560 (≈ January 4, 2027)
- **Activation: block 1,630,000** (≈ January 5, 2027)
- End of the migration window: block 1,716,400 (≈ March 7, 2027)

## What changes for a masternode

- The collateral stays **1,000,000 XLN**. Only the address changes: it must sit on a new address that starts with **Lq**.
- The masternode key (`masternodeprivkey`) becomes post-quantum and starts with **`pq:`**.
- **From block 1,630,000, a masternode whose collateral is on an old address is no longer paid.** The sooner you migrate after activation, the less reward you miss.
- The collateral can move to the Lq address only **after** activation. **Never send coins to an Lq address before block 1,630,000.**
- After block 1,716,400, coins left on old addresses can no longer be moved.

---

## A) Masternode on your own server (VPS), controlled by the desktop wallet

### Before activation (by December 31, 2026)

1. **Upgrade the desktop wallet** to 5.5 (Windows, Mac or Linux) and let it sync.
2. **Upgrade the masternode server** to 5.5: stop the node, replace `lunariumcoind` and `lunariumcoin-cli` with the 5.5 files for your Ubuntu version (22.04 or 26.04; the 22.04 package also runs on 24.04), start it again and check that it syncs.
3. **Back up** the wallet (the wallet's **Backup** button, or a copy of `wallet.dat`).
4. **Keep at least 5 XLN extra** in the wallet, besides the collateral, to pay the fee of the collateral transaction.
5. *(Recommended)* **Switch to the post-quantum masternode key now**, to save time on activation day:
   - on the server: `lunariumcoin-cli createmasternodekey pq` → copy the `pq:...` key;
   - in the server's `~/.lunariumcoin/lunariumcoin.conf`, replace `masternodeprivkey=` with the `pq:...` key and restart the node;
   - in the wallet's `masternode.conf`, replace the old key with the `pq:...` key on the masternode's line, restart the wallet and click **Activate** on the masternode.
   - Until activation, the masternode keeps working normally with the new key.

### After activation (from block 1,630,000)

6. **Release the old collateral:** in **Masternodes → 📝 Edit masternode.conf**, put `#` at the start of the masternode's line and restart the wallet. (The wallet locks the collateral while the line is active.)
7. **Create an Lq address:** in **Receive**, create a new address (after activation it is an `Lq...` address).
8. **Send exactly 1,000,000 XLN** to that Lq address. The fee comes from the extra coins.
9. **Wait for 15 confirmations** (about 15 minutes).
10. **Get the txid and index** of the new collateral: in the wallet console, `getmasternodeoutputs`.
11. **If you skipped step 5,** create the `pq:...` key on the server now (`createmasternodekey pq`), put it in `masternodeprivkey=` and restart the node.
12. **Update `masternode.conf`:** delete the old line and write the new one:
    `alias SERVER_IP:13990 pq:YOUR_KEY NEW_TXID NEW_INDEX`
    Save and restart the wallet.
13. **Start the masternode:** the **Activate** button on the **Masternodes** page (or in the console: `startmasternode alias false alias_name`).
14. **Wait 10 to 15 minutes:** the status changes to **ENABLED** and rewards start arriving on the Lq address.
15. **Move the rest of your coins** from old addresses with the wallet's **"Migrate coins to Lq"** button, before block 1,716,400.
16. **Make a new backup** of the wallet. The Lq keys are not in older backups.

---

## A2) Masternode on your own server (VPS), controlled by the Android app

The server is upgraded as in section A (step 2). In the app (version 5.5):

**Before activation**

1. Update the app to 5.5 and make a **Backup**.
2. *(Recommended)* On the server: `lunariumcoin-cli createmasternodekey pq`, put the `pq:...` key in `masternodeprivkey=` and restart the node.
3. In the app, under **Masternodes**, tap **✕ Remove** on the masternode and add it again with **Masternode on my VPS**, using the same collateral and the `pq:...` key → **Save and start**. Until activation it keeps working normally.

**After activation (block 1,630,000)**

4. Tap **✕ Remove** on the masternode (this only releases the collateral in the app; it does not delete any coins).
5. Send **exactly 1,000,000 XLN** to an **Lq** address of the app and wait for **15 confirmations**.
6. In **Masternode on my VPS**, choose the new collateral (Lq address) and use the server's `pq:...` key → **Save and start**.
7. Within 10 to 15 minutes the status becomes **ENABLED**.

The app warns you if something is missing: Lq collateral with an old key, or old collateral after activation.

---

## B) Masternode hosted by Mundo Lunarium (team server)

The team upgrades the masternode server. You only take care of the collateral:

1. **Before activation:** upgrade the wallet to 5.5, make a backup and keep at least 5 XLN extra for the fee.
2. **After activation:** follow steps 6 to 9 of section A (release the collateral, create an Lq address, send exactly 1,000,000 XLN, wait for 15 confirmations).
3. **Send the txid of the new collateral to the team** through the official Telegram group (https://t.me/+ctL9XBvKQW42ZGUx). The team switches your masternode's key and sends back the new `masternode.conf` line.
4. **Paste the new line into `masternode.conf`**, restart the wallet and click **Activate**.
5. Within 10 to 15 minutes the status becomes **ENABLED**.

Your hosted masternode is **not removed** while you move the collateral.

---

## Staking in v5.5

The staking rules depend on where the wallet runs.

**Desktop wallet (Windows and Mac)**

- It stakes only if the wallet **has a password**.
- **No password yet?** In **Settings → Security**, type a password and click **Encrypt wallet**. Then make a **new backup**. Keep the password safe: without it, nobody can recover the coins.
- **To turn staking on:** in **Settings → Security**, type the password and click **Unlock for staking only**. The wallet stakes, but still asks for the password to send coins.
- **To avoid repeating this every time the PC starts:** tick **"Keep staking active automatically (even after restarting the PC)"**.

**Linux server (`lunariumcoind`)**

- **Wallet without a password:** staking starts by itself when the node starts.
- **To turn staking off:** add `staking=0` to `lunariumcoin.conf` and restart the node.
- **Wallet with a password:** after each node start, run
  ` lunariumcoin-cli walletpassphrase "YOUR_PASSWORD" 0 true`
  - `0` keeps the wallet unlocked until the node restarts;
  - `true` unlocks **for staking only**, so sending coins still needs the password;
  - the space at the start of the line keeps the password out of the shell history.
- **To check:** `lunariumcoin-cli getstakingstatus` must show `"staking_active": true`.

**Coins and Lq addresses**

- Coins on old addresses keep staking until block 1,716,400.
- Coins sent to an **Lq** address start staking after **600 confirmations** (about 10 hours). This applies to any received coin, as it does today.
- Move your coins to Lq calmly, but before block 1,716,400. After that block, coins on old addresses can no longer move or stake.

---

## Common problems

- **"Collateral not found" / "Not capable":** the new collateral does not have 15 confirmations yet, or the txid/index in `masternode.conf` is wrong. Check with `getmasternodeoutputs`.
- **The status never reaches ENABLED:** check that the server runs 5.5 with the same `pq:...` key that is in `masternode.conf`; restart the node and click **Activate** again.
- **The new masternode does not show up in the list (same IP as the old one):** the network still keeps the old masternode on that IP. This can last up to about 2 hours after the old collateral is spent. Wait and click **Activate** again.
- **I cannot send the collateral:** the masternode's line is still active in `masternode.conf` (step 6), or there is not enough balance for the fee (keep 5 XLN extra).

## Security

- Download 5.5 **only from the official LunariumCoin GitHub**.
- The masternode's `pq:...` key and the wallet's `Sq...` keys are secret. The team **never** asks for your recovery phrase or wallet keys.
- Keep the Sq keys on paper, offline.
