/* Facing tests in CAROM2.EXE, with their complete instruction words. Same list
 * as nclip_exact_sites in game.toml. */
#ifndef BB_WIDE_SITES_H
#define BB_WIDE_SITES_H

#include <stdint.h>

#define BB_WIDE_NCLIP_COUNT 21

static const uint32_t bb_wide_nclip_address[BB_WIDE_NCLIP_COUNT] = {
    0x80078270u, 0x8007DDD8u, 0x8007E080u, 0x8007E348u, 0x8007E608u, 0x8007E8B4u,
    0x8007EB74u, 0x8007EE30u, 0x8007F098u, 0x8007F2F8u, 0x8007F558u, 0x8007F7C0u,
    0x8007FAB0u, 0x8007FDA0u, 0x80080098u, 0x80080388u, 0x800806B8u, 0x80080A34u,
    0x80080DC8u, 0x800811B8u, 0x800814F4u,
};

static const uint32_t bb_wide_nclip_expected[BB_WIDE_NCLIP_COUNT] = {
    0x1C40000Au, 0x18400075u, 0x1840007Du, 0x1840007Du, 0x18400076u, 0x1840007Bu,
    0x1840007Au, 0x18400065u, 0x18400065u, 0x18400065u, 0x18400065u, 0x18400087u,
    0x18400087u, 0x18400087u, 0x18400087u, 0x18400097u, 0x184000AAu, 0x184000B0u,
    0x184000C7u, 0x18400098u, 0x184000ABu,
};

#endif
