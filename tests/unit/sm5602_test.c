// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include "sm5602_data.h"

static void test_soc_bounds(void)
{
    unsigned int percent, fraction, raw;

    for (percent = 0; percent < 100; percent++)
        for (fraction = 0; fraction < 256; fraction++)
            assert(sm5602_decode(SM5602_SOC, percent * 256 + fraction) == (int)percent);
    for (raw = 100 * 256; raw < 0x8000; raw++)
        assert(sm5602_decode(SM5602_SOC, raw) == 100);
    for (raw = 0x8000; raw <= 0xffff; raw++)
        assert(sm5602_decode(SM5602_SOC, raw) == -ENODATA);
}

static void test_other_registers(void)
{
    unsigned int raw;

    for (raw = 0; raw <= 0xffff; raw++) {
        long long magnitude = raw % 0x8000;
        long long delta = 1800 * magnitude / 19622;
        long long millivolts = raw < 0x8000 ? 2700 + delta : 2700 - delta;
        int voltage = raw == 0xffff || millivolts <= 0 ? -ENODATA : (int)millivolts * 1000;
        int cycles = raw == 0xffff ? -ENODATA : (int)(raw % 512);

        assert(sm5602_decode(SM5602_VOLTAGE, raw) == voltage);
        assert(sm5602_decode(SM5602_CYCLES, raw) == cycles);
    }
}

static void test_readiness_bounds(void)
{
    unsigned int raw;

    for (raw = 0; raw <= 0xffff; raw++) {
        int version = raw != 0xffff && raw / 256 >= 6 && raw % 256 >= 1 ? 0 : -ENODATA;
        int status = raw != 0xffff && (raw / 16) % 2 ? 0 : -ENODATA;

        assert(sm5602_ready(0x10, raw) == version);
        assert(sm5602_ready(raw, 0x0601) == status);
        assert(sm5602_ready(raw, 0x0602) == status);
    }
}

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
    assert(sm5602_decode(SM5602_SOC, 100 * 256 + 1) == 100);
    assert(sm5602_decode(SM5602_SOC, 100 * 256 + 255) == 100);
    assert(sm5602_decode(SM5602_SOC, 101 * 256) == 100);
    assert(sm5602_decode(SM5602_SOC, 0x7fff) == 100);
    assert(sm5602_decode(SM5602_SOC, 0x8000) == -ENODATA);
    assert(sm5602_decode(SM5602_SOC, 0x8001) == -ENODATA);
    assert(sm5602_decode(SM5602_VOLTAGE, 0) == 2700000);
    assert(sm5602_decode(SM5602_VOLTAGE, 19622) == 4500000);
    assert(sm5602_decode(SM5602_VOLTAGE, 19622 | 0x8000) == 900000);
    assert(sm5602_decode(SM5602_VOLTAGE, 0xfffe) == -ENODATA);
    assert(sm5602_decode(SM5602_CYCLES, 0x1ff) == 511);
    assert(sm5602_decode(SM5602_CYCLES, 0x20a) == 10);
    assert(sm5602_decode(SM5602_CYCLES, 0xffff) == -ENODATA);
    assert(sm5602_decode(SM5602_ID, 0) == -EINVAL);
    test_soc_bounds();
    test_other_registers();
    test_readiness_bounds();
    return 0;
}
