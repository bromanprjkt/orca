// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include "topaz_bq2589x_data.h"

int main(void)
{
    static const int parts[8][4] = {
        { -ENODEV, 0, 0, -ENODEV },
        { 1, 1, 1, 1 },
        { -ENODEV, -ENODEV, -ENODEV, -ENODEV },
        { 3, 3, 3, 3 },
        { 4, 4, 4, 4 },
        { -ENODEV, -ENODEV, -ENODEV, -ENODEV },
        { -ENODEV, -ENODEV, -ENODEV, -ENODEV },
        { 7, 7, 7, 7 },
    };
    static const unsigned int external_vbus[] = { 1, 1, 1, 1, 1, 1, 1, 0 };
    struct topaz_bq2589x_state state;
    int raw;

    assert(TOPAZ_BQ2589X_ID == 0x14);
    assert(TOPAZ_BQ2589X_STATUS == 0x0b);
    for (raw = 0; raw <= 0xff; raw++) {
        int expected = raw >= 0x80 ? -ENODEV : parts[(raw / 8) % 8][raw % 4];

        assert(topaz_bq2589x_identify(raw) == expected);
        assert(topaz_bq2589x_decode(raw, &state) == 0);
        assert(state.online == ((raw / 4) % 2 && external_vbus[raw / 32]));
        assert(state.charge == (unsigned int)((raw / 8) % 4));
    }
    assert(topaz_bq2589x_identify(-ENXIO) == -ENXIO);
    assert(topaz_bq2589x_identify(0x100) == -ENODEV);
    state.online = 9;
    state.charge = 9;
    assert(topaz_bq2589x_decode(-EIO, &state) == -EIO);
    assert(state.online == 9 && state.charge == 9);
    assert(topaz_bq2589x_decode(0x100, &state) == -ENODATA);
    assert(state.online == 9 && state.charge == 9);
    return 0;
}
