/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "openrac/guest.h"
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>

uint8_t* openrac_guest_base;

/* Stand-ins for the runtime's lookups: the answer tells the program loaded and which was asked. */
gaddr openrac_relocate_low = 0x1000, openrac_relocate_high = 0x2000;
uint32_t openrac_relocate_epoch = OPENRAC_NO_EPOCH;
static uint32_t program = 1, lookups;
gaddr openrac_relocate_data(gaddr address) {
    ++lookups;
    return address + program * 0x10000u;
}
gaddr openrac_relocate_level_data(int from, gaddr address) {
    ++lookups;
    return address + program * 0x10000u + (uint32_t)from * 0x1000000u;
}

static gaddr data_site(void) { return OPENRAC_DATA(0x1234u); }
static gaddr level_site(void) { return OPENRAC_LDATA(3, 0x1234u); }
static gaddr other_level_site(void) { return OPENRAC_LDATA(4, 0x1234u); }

/* A place that names a global by a constant keeps its answer until the program changes. */
static void answers_kept_at_their_site(void) {
    /* A game that does not say when its program changes: every access asks. */
    assert(data_site() == 0x11234u && level_site() == 0x3011234u);
    program = 2;
    assert(data_site() == 0x21234u && level_site() == 0x3021234u);
    assert(lookups == 4);
    /* One that does: asked once in each epoch. */
    for (uint32_t epoch = 1; epoch <= 3; ++epoch) {
        program = 2 + epoch;
        openrac_relocate_epoch = epoch;
        lookups = 0;
        for (int i = 0; i < 3; ++i) {
            assert(data_site() == 0x1234u + program * 0x10000u);
            assert(level_site() == 0x3001234u + program * 0x10000u);
            assert(other_level_site() == 0x4001234u + program * 0x10000u);
        }
        assert(lookups == 3);
    }
    /* An address that is no constant is asked for each time. */
    lookups = 0;
    for (volatile gaddr a = 0x1100u; a < 0x1108u; a = a + 4) {
        const gaddr at = a;
        assert(OPENRAC_DATA(at) == at + program * 0x10000u);
        assert(OPENRAC_LDATA(1, at) == at + program * 0x10000u + 0x1000000u);
    }
    assert(lookups == 4);
    /* Outside the relocated range an address is itself. */
    assert(OPENRAC_DATA(0x3000u) == 0x3000u);
}

int main(void) {
    answers_kept_at_their_site();
    openrac_guest_base = calloc(1, OPENRAC_COMPACT_SIZE);
    assert(openrac_guest_base);
    assert(OPENRAC_COMPACT_SIZE < 66u * 1024u * 1024u);
    GREF(uint32_t, 0x1234) = 0x12345678;
    assert(GREF(uint32_t, GUEST_RAM_UNCACHED + 0x1234) == 0x12345678);
    GREF(uint32_t, GUEST_RAM_UNCACHED_ACCEL + 0x1234) = 0xABCDEF01;
    assert(GREF(uint32_t, 0x1234) == 0xABCDEF01);
    /* RAM's last word through both aliases: their second top byte (0x21, 0x31). */
    GREF(uint32_t, GUEST_RAM_SIZE - 4) = 0x0BADF00Du;
    assert(GREF(uint32_t, GUEST_RAM_UNCACHED + GUEST_RAM_SIZE - 4) == 0x0BADF00Du);
    assert(GREF(uint32_t, GUEST_RAM_UNCACHED_ACCEL + GUEST_RAM_SIZE - 4) == 0x0BADF00Du);
    assert(G(GUEST_RAM_UNCACHED + GUEST_RAM_SIZE - 4) == G(GUEST_RAM_SIZE - 4));
    const gaddr regions[] = {GUEST_RAM, GUEST_EE_REGS, GUEST_VU_MEM, GUEST_GS_REGS,
                            GUEST_SCRATCHPAD, GUEST_PORT, GUEST_PORT_LOW, GUEST_PORT_WORLDS};
    const uint32_t sizes[] = {GUEST_RAM_SIZE, GUEST_EE_REGS_SIZE, GUEST_VU_MEM_SIZE,
                             GUEST_GS_REGS_SIZE, GUEST_SCRATCHPAD_SIZE, GUEST_PORT_SIZE,
                             GUEST_PORT_LOW_SIZE, GUEST_PORT_WORLDS_SIZE};
    for (unsigned i = 0; i < sizeof(regions) / sizeof(regions[0]); ++i) {
        const gaddr first = regions[i], last = first + sizes[i] - 1;
        assert(GADDR(G(first)) == first && GADDR(G(last)) == last);
        GREF(uint8_t, last) = (uint8_t)(10 + i);
    }
    for (unsigned i = 0; i < sizeof(regions) / sizeof(regions[0]); ++i)
        assert(GREF(uint8_t, regions[i] + sizes[i] - 1) == 10 + i);
    free(openrac_guest_base);
    return 0;
}
