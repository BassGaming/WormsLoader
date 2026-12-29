// Checks how the players' "Max outage" settings become one limit (outage.h).
#include "../outage.h"
#include <cstdio>
#define CHECK(x) do { if (!(x)) { printf("outagetest FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
    CHECK(longer_outage(120, "300") == 300); // the longest setting wins
    CHECK(longer_outage(300, "120") == 300);
    CHECK(longer_outage(120, "") == 120);    // not known yet
    CHECK(longer_outage(120, "junk") == 120 && longer_outage(120, "-5") == 120);
    CHECK(longer_outage(120, "999999") == kMaxOutage);
    CHECK(base_outage(300, 120, 200) == 300); // offline: keeps the agreed limit
    CHECK(base_outage(300, 120, 301) == 120); // match over: own setting again
    CHECK(base_outage(120, 200, 1) == 200);   // raised during a match
    puts("outagetest ok");
    return 0;
}
