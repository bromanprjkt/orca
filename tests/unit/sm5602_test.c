// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include "sm5602_data.h"

int main(void)
{
    assert(sm5602_ready(0x10, 0x0601) == 0);
    assert(sm5602_ready(0x10, 0x0602) == 0);
    assert(sm5602_ready(0x10, 0x0701) == 0);
    assert(sm5602_ready(0x10, 0x0702) == 0);
    assert(sm5602_ready(0, 0x0602) == -ENODATA);
    assert(sm5602_ready(0x10, 0x0502) == -ENODATA);
    assert(sm5602_ready(0x10, 0x0501) == -ENODATA);
    assert(sm5602_ready(0x10, 0x0600) == -ENODATA);
    assert(sm5602_ready(0x10, 0) == -ENODATA);
    assert(sm5602_ready(0x0f, 0x0601) == -ENODATA);
    assert(sm5602_ready(0x90, 0x0601) == 0);
    assert(sm5602_ready(0xffff, 0x0602) == -ENODATA);
    assert(sm5602_ready(0x10, 0xffff) == -ENODATA);
    assert(sm5602_decode(SM5602_SOC, 0) == 0);
    assert(sm5602_decode(SM5602_SOC, 50 * 256 + 255) == 50);
    assert(sm5602_decode(SM5602_SOC, 100 * 256) == 100);
    assert(sm5602_decode(SM5602_SOC, 100 * 256 + 1) == -ENODATA);
    assert(sm5602_decode(SM5602_SOC, 0x8001) == -ENODATA);
    assert(sm5602_decode(SM5602_VOLTAGE, 0) == 2700000);
    assert(sm5602_decode(SM5602_VOLTAGE, 19622) == 4500000);
    assert(sm5602_decode(SM5602_VOLTAGE, 19622 | 0x8000) == 900000);
    assert(sm5602_decode(SM5602_VOLTAGE, 0xfffe) == -ENODATA);
    assert(sm5602_decode(SM5602_CYCLES, 0x1ff) == 511);
    assert(sm5602_decode(SM5602_CYCLES, 0x20a) == 10);
    assert(sm5602_decode(SM5602_CYCLES, 0xffff) == -ENODATA);
    assert(sm5602_decode(SM5602_ID, 0) == -EINVAL);
    return 0;
}
