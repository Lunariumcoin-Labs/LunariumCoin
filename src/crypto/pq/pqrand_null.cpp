// Copyright (c) 2026 The LUNARIUMCOIN Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// libbitcoinconsensus only verifies signatures. The vendored ML-DSA code still
// references randombytes() from its signing functions, so the consensus library
// gets this stub: any attempt to generate keys or sign there fails.

#include <cstddef>
#include <cstdint>

extern "C" int PQCLEAN_randombytes(uint8_t* output, size_t n)
{
    (void)output;
    (void)n;
    return -1;
}
