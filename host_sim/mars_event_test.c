/* The Mars opposition searches (mars_event.c) pinned against the
 * 2000..2060 census: every opposition the census found must come back
 * from mars_opposition_before within the 1-hour pick lattice, and the
 * super/micro census bounds must fire on exactly the oppositions the
 * bounds were derived from (the Moon's scan_test plays this role for
 * the lunation searches). The census itself ran against the Python twin
 * (assets/images/moon/moon/mars_astro.py, the same eraPlan94 model);
 * the envelope + the fire sets are documented in core/mars_event.c.
 *
 * Built by host_sim/CMakeLists.txt (ctest: mars_opposition_census).
 */
#include "mars_event.h"
#include <stdio.h>

static int fails = 0;

#define CHECK(cond, ...)                                                                                               \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            printf("FAIL: " __VA_ARGS__);                                                                              \
            printf("\n");                                                                                              \
            fails++;                                                                                                   \
        }                                                                                                              \
    } while (0)

/* The census oppositions (the refined peaks, 1-hour lattice) 2000-2060,
 * opposition side only (< 1.2 AU). mars_opposition_before(e + 1 day)
 * must return e within the lattice step. */
static const long long OPPS[] = {
    /* 2001-06-13T15:00 */ 992444400LL,  /* 2003-08-28T21:00 */ 1062104400LL,
    /* 2005-11-07T08:00 */ 1131350400LL,
    /* 2007-12-24T19:00 */ 1198522800LL, /* 2010-01-29T19:00 */ 1264791600LL,
    /* 2012-03-03T21:00 */ 1330808400LL,
    /* 2014-04-08T22:00 */ 1396994400LL, /* 2016-05-22T10:00 */ 1463911200LL,
    /* 2018-07-27T02:00 */ 1532656800LL,
    /* 2020-10-14T02:00 */ 1602640800LL, /* 2022-12-08T04:00 */ 1670472000LL,
    /* 2025-01-16T02:00 */ 1736992800LL,
    /* 2027-02-19T16:00 */ 1803052800LL, /* 2029-03-25T09:00 */ 1869123600LL,
    /* 2031-05-04T12:00 */ 1935662400LL,
    /* 2033-06-27T21:00 */ 2003518800LL, /* 2035-09-16T00:00 */ 2073513600LL,
    /* 2037-11-19T09:00 */ 2142234000LL,
    /* 2040-01-02T14:00 */ 2209125600LL, /* 2042-02-06T12:00 */ 2275300800LL,
    /* 2044-03-11T13:00 */ 2341314000LL,
    /* 2046-04-17T19:00 */ 2407604400LL, /* 2048-06-03T13:00 */ 2474802000LL,
    /* 2050-08-14T08:00 */ 2544076800LL,
    /* 2052-10-28T08:00 */ 2613715200LL, /* 2054-12-17T21:00 */ 2681154000LL,
    /* 2057-01-24T01:00 */ 2747523600LL,
    /* 2059-02-27T06:00 */ 2813551200LL,
};

int main(void) {
    const int n = (int)(sizeof(OPPS) / sizeof(OPPS[0]));
    for (int i = 0; i < n; i++) {
        const long long e = OPPS[i];
        const long long got = mars_opposition_before(e + 86400);
        CHECK(got >= e - 3600 && got <= e + 3600, "opposition_before(%lld) = %lld, census %lld (off %lld s)", e + 86400,
              got, e, (long long)(got - e));
    }
    printf("opposition search: %d census epochs checked\n", n);

    /* The census flags at the opposition instants. */
    struct {
        long long e;
        int sup, mic;
        const char *tag;
    } flags[] = {
        {1062104400LL, 1, 0, "2003-08-28 (55.78M, super)"},    {2544076800LL, 1, 0, "2050-08-14 (55.97M, super)"},
        {1330808400LL, 0, 1, "2012-03-03 (100.83M, micro)"},   {1803052800LL, 0, 1, "2027-02-19 (101.42M, micro)"},
        {2275300800LL, 0, 1, "2042-02-06 (100.51M, micro)"},   {2813551200LL, 0, 1, "2059-02-27 (101.27M, micro)"},
        {1736992800LL, 0, 0, "2025-01-16 (96.29M, ordinary)"}, {1532656800LL, 0, 0, "2018-07-27 (57.78M, ordinary)"},
        {2073513600LL, 0, 0, "2035-09-16 (57.11M, ordinary)"}, {2341314000LL, 0, 0, "2044-03-11 (99.91M, ordinary)"},
        {1748736000LL, 0, 0, "2025-06-01 (ordinary day)"},
    };
    for (unsigned i = 0; i < sizeof(flags) / sizeof(flags[0]); i++) {
        moon_event_t ev;
        mars_event_classify(flags[i].e, &ev);
        CHECK((int)ev.super_moon == flags[i].sup, "%s: super=%d want %d", flags[i].tag, (int)ev.super_moon,
              flags[i].sup);
        CHECK((int)ev.micro_moon == flags[i].mic, "%s: micro=%d want %d", flags[i].tag, (int)ev.micro_moon,
              flags[i].mic);
        CHECK(!ev.blood && !ev.harvest && !ev.blue, "%s: moon-only flag set", flags[i].tag);
    }

    /* The 18 h window edges around the 2003 opposition. */
    moon_event_t ev;
    const long long o = 1062104400LL;
    mars_event_classify(o - 17 * 3600, &ev);
    CHECK(ev.super_moon, "O-17h: super lost");
    mars_event_classify(o + 17 * 3600, &ev);
    CHECK(ev.super_moon, "O+17h: super lost");
    mars_event_classify(o - 19 * 3600, &ev);
    CHECK(!ev.super_moon && !ev.micro_moon, "O-19h: window leaked");
    mars_event_classify(o + 19 * 3600, &ev);
    CHECK(!ev.super_moon && !ev.micro_moon, "O+19h: window leaked");

    printf("%s: %d failure(s)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
