#include "../boards/ws175/cst9217.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

int main() {
    uint16_t x = 0, y = 0;
    cst9217::Report report = {0x06, 0, 0, 0, 0, 1, 0xab};
    // Include all edges and the low nibbles of both packed coordinates.
    for (unsigned i = 0; i < 466; ++i) {
        for (unsigned j = 0; j < 466; ++j) {
            report[1] = i >> 4;
            report[2] = j >> 4;
            report[3] = ((i & 15) << 4) | (j & 15);
            assert(cst9217::decode(report, x, y));
            assert(x == 465 - i && y == 465 - j);
        }
    }
    report[3] = 0x12; // y = 466
    assert(!cst9217::decode(report, x, y));
    report[3] = 0x21; // x = 466
    assert(!cst9217::decode(report, x, y));
    report[3] = 0x11;
    report[0] = 0x16;
    report[5] = 2;
    assert(cst9217::decode(report, x, y));
    for (int i : {0, 4, 5, 6}) {
        const auto before = report[i];
        report[i] = i == 4 ? 0x80 : 0;
        assert(!cst9217::decode(report, x, y));
        report[i] = before;
    }
    report[5] = 3;
    assert(!cst9217::decode(report, x, y));
    puts("CST9217 packet and mirror tests passed");
}
