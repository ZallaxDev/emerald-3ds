#ifndef RA_HARDWARE_BENCHMARK_H
#define RA_HARDWARE_BENCHMARK_H
#include <stdbool.h>
#include <stdint.h>
#ifndef RA_BENCH_FRAMES
#define RA_BENCH_FRAMES 600
#endif
enum { RA_BENCH_RULES = 195, RA_BENCH_REGIONS = 99 };
typedef struct {
    unsigned rows, active, requests, events, denied, frames, over4ms, over8ms, over16ms;
    uint32_t mapAvgUs, evalAvgUs, totalAvgUs, p95Us, peakUs;
    bool ok;
} RaBenchResult;
uint32_t RaBenchGuest(unsigned region);
char *RaBenchMakeSet(void);
RaBenchResult RaBenchBaseline(const char *set);
RaBenchResult RaBenchOptimized(const char *set);
#endif

