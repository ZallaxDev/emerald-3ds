#!/usr/bin/env python3
"""The frame's pacing (src/video/report.inc): FramePace, PaceTaken, SwapSettle.

A picture a refresh at most and no refresh thrown away: played over a made-up
clock with a CPU and a GPU of given times, against C3D_FRAME_SYNCDRAW's wait.
"""
import argparse
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

HEAD = r'''
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#define SYSCLOCK_ARM11 1000000.0 /* a tick is a microsecond */
#define C3D_FRAME_SYNCDRAW 1
#define REFRESH 16715u
typedef uint8_t u8;
static uint64_t now;
static uint64_t svcGetSystemTick(void) { return now; }
/* The bottom screen's VBlank falls half a refresh after the top one's. */
static uint32_t C3D_FrameCounter(int id) { return (uint32_t)((now + (id ? REFRESH / 2u : 0u)) / REFRESH) + 1u; }
static void gspWaitForAnyEvent(void) { now += 50; }
static int paceSetting = 1;
static int CtrSettings_GetInt(const char *key, int missing) { (void)key; (void)missing; return paceSetting; }
static struct { uint32_t frames; } sStats;
static struct { float waitMs; } sReport;
static uint32_t sSwapVBlank, sSwaps;
'''

BODY = r'''
static uint64_t gpuEnd;     /* when the GPU ends the picture before */
static unsigned doubled;    /* two swaps between two VBlanks, or drawn over */

/* `pictures` of a CPU that takes `cpu` us in the frame and `game` out of it,
 * and a GPU that takes `gpu` from `kick` us into the frame, every `slow`-th
 * one `extra` more: the time they take. */
static double Play(unsigned pictures, unsigned cpu, unsigned game, unsigned kick, unsigned gpu,
                   unsigned slow, unsigned extra)
{
    uint64_t start = now;

    gpuEnd = now; doubled = 0; sSwaps = 0;
    PaceTaken();
    for (unsigned i = 0; i < pictures; ++i) {
        uint64_t begin, world, last = gpuEnd;
        uint32_t lastSwap = sSwapVBlank;
        u8 flags;

        now += game;
        flags = FramePace();
        if (flags & C3D_FRAME_SYNCDRAW) {
            uint32_t a = C3D_FrameCounter(0), b = C3D_FrameCounter(1);
            while (C3D_FrameCounter(0) == a || C3D_FrameCounter(1) == b) gspWaitForAnyEvent();
        }
        if (now < last) now = last;
        begin = now;
        PaceTaken();
        ++sStats.frames;
        world = begin + kick + gpu + (slow && i % slow == 0 ? extra : 0);
        now = begin + cpu;
        SwapSettle();
        gpuEnd = world > now ? world : now;
        /* the swap: the VBlank count the GPU's end falls in */
        {
            uint64_t back = now;
            now = gpuEnd; sSwapVBlank = C3D_FrameCounter(0); now = back;
        }
        doubled += sSwaps != 0 && sSwapVBlank == lastSwap;
        ++sSwaps;
    }
    return (double)(now - start) / 1000.0;
}

static double Fps(unsigned pictures, double ms) { return pictures * 1000.0 / ms; }

int main(void)
{
    /* Everything in time: the display's rate, never more. */
    double fps = Fps(600, Play(600, 9000, 2000, 3000, 9000, 0, 0));
    assert(fps > 59.0 && fps < 60.1 && doubled == 0);
    /* No work at all: no faster either. */
    fps = Fps(600, Play(600, 100, 100, 0, 100, 0, 0)); assert(fps > 59.0 && fps < 60.1 && doubled == 0);
    /* The world per eye on an Old 3DS, the GPU 19 ms from the frame's start:
     * a picture every 19 ms, where SYNCDRAW's wait gave them much later. */
    fps = Fps(600, Play(600, 13100, 1700, 3700, 15300, 0, 0));
    assert(fps > 51.5 && fps < 53.0 && doubled == 0);
    paceSetting = 0; sStats.frames += 64;
    double before = Fps(600, Play(600, 13100, 1700, 3700, 15300, 0, 0));
    assert(before < fps - 4.0);
    paceSetting = 1; sStats.frames += 64;
    /* A late picture, then quick ones: none is written over the one still
     * waiting for its VBlank, and the rate comes back. */
    fps = Fps(600, Play(600, 6000, 1500, 1000, 7000, 7, 14000));
    assert(doubled == 0 && fps > 52.0 && fps < 60.1);
    fps = Fps(600, Play(600, 2000, 500, 200, 2000, 3, 21000)); assert(doubled == 0 && fps < 60.1);
    printf("PASS frame pace: a picture a refresh and never more, late pictures not waited for twice (%.1f fps, %.1f before), none swapped twice in a refresh\n",
           Fps(600, Play(600, 13100, 1700, 3700, 15300, 0, 0)), before);
    return 0;
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cc', default='cc')
    args = parser.parse_args()
    report = (ROOT / 'src/video/report.inc').read_text(encoding='utf-8')
    begin = report.index('static uint32_t sPaceSeen[2];')
    end = report.index('static void ChainQueueDone(void)', begin)
    (ROOT / 'build').mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='frame-pace-', dir=ROOT / 'build') as temp:
        path, exe = Path(temp) / 'test.c', Path(temp) / 'test.exe'
        path.write_text(HEAD + report[begin:end] + BODY, encoding='utf-8')
        subprocess.run([args.cc, '-std=c99', '-O2', '-Wall', '-Wextra', '-Werror', str(path), '-o', str(exe), '-lm'], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    main()
