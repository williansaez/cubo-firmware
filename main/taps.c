#include "taps.h"

#define SHORTEST 3   // ticks of 10 ms; less than this is noise
#define RELEASED 4   // contact noise does not split a touch
#define LONG 60
#define GAP 38       // wait for one more touch

int taps_feed(bool touched) {
    static int held, idle, taps;
    static bool done;
    if (touched) {
        idle = 0;
        if (++held == LONG) {
            taps = 0;
            done = true;
            return TAPS_LONG;
        }
        return 0;
    }
    idle++;
    if (held && idle >= RELEASED) {
        if (held >= SHORTEST && !done) taps++;
        held = 0;
        done = false;
    }
    if (taps && !held && idle >= GAP) {
        int n = taps;
        taps = 0;
        return n;
    }
    return 0;
}
