"""The game's own clock: put on the console's hour (SYNC CLOCK), and the
bedroom's clock starting at it. The production functions with the game's own
time arithmetic and a console clock under control."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from voxel_runtime_test import function, ROOT


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--tree", type=Path, default=ROOT.parent)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()
    game = (ROOT / "src/3ds_game_full.c").read_text(encoding="utf-8")
    rtc = (args.tree / "src/rtc.c").read_text(encoding="utf-8")
    wall = (args.tree / "src/wallclock.c").read_text(encoding="utf-8")
    hands = function(wall, "void CB2_StartWallClock(void)")
    hands = hands[hands.index("#ifdef PLATFORM_3DS") + len("#ifdef PLATFORM_3DS"):]
    hands = hands[:hands.index("#endif")]
    source = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
typedef uint8_t u8; typedef uint16_t u16; typedef int8_t s8; typedef int16_t s16; typedef int32_t s32;
#define RTC_ERR_FLAG_MASK 0x0FF0
#define SECONDS_PER_MINUTE 60
#define MINUTES_PER_HOUR 60
#define HOURS_PER_DAY 24
#define FLAG_SYS_CLOCK_SET 1
enum { MONTH_JAN = 1 };
enum { PERIOD_AM, PERIOD_PM };
struct Time { s16 days; s8 hours, minutes, seconds; };
struct SiiRtcInfo { u8 month, day, hour, minute, second; };
static struct { struct Time localTimeOffset, lastBerryTreeUpdate; } sSave, *gSaveBlock2Ptr = &sSave;
static struct Time gLocalTime;
static int sDays, sSeconds;
static bool sSet = true;
static u16 sError;
static bool FlagGet(int flag) { (void)flag; return sSet; }
static u16 RtcGetErrorStatus(void) { return sError; }
static u8 Bcd(int value) { return (value / 10) << 4 | value % 10; }
static unsigned ConvertBcdToBinary(u8 bcd) { return (bcd >> 4) * 10 + (bcd & 15); }
static u16 RtcGetDayCount(struct SiiRtcInfo *rtc) { (void)rtc; return sDays; }
static void RtcGetInfo(struct SiiRtcInfo *rtc)
{
    rtc->hour = Bcd(sSeconds / 3600); rtc->minute = Bcd(sSeconds / 60 % 60); rtc->second = Bcd(sSeconds % 60);
}
static int Total(struct Time t) { return t.days * 86400 + t.hours * 3600 + t.minutes * 60 + t.seconds; }
''' + function(rtc, "void RtcCalcTimeDifference(") + function(game, "static void ShiftTime(") \
        + function(game, "bool CtrGame_SetLocalTimeToConsole(") + r'''
static void Hands(int *hours, int *minutes, int *period, int *minuteAngle, int *hourAngle)
{
    struct { int tHours, tMinutes, tPeriod, tMinuteHandAngle, tHourHandAngle; } gTasks[1] = {{10, 0, 0, 0, 300}};
    int taskId = 0;
''' + hands + r'''
    *hours = gTasks[0].tHours; *minutes = gTasks[0].tMinutes; *period = gTasks[0].tPeriod;
    *minuteAngle = gTasks[0].tMinuteHandAngle; *hourAngle = gTasks[0].tHourHandAngle;
}
int main(void)
{
    struct SiiRtcInfo now = {0};
    struct Time after;
    int h, m, p, ma, ha;

    /* Every hour of the console against every wrong hour of the game. */
    sDays = 9800;
    for (sSeconds = 0; sSeconds < 86400; sSeconds += 1777)
        for (int wrong = 0; wrong < 86400; wrong += 1801)
            for (int day = 0; day < 3; ++day)
            {
                int console = sSeconds, berries, local;

                RtcGetInfo(&now);
                gLocalTime = (struct Time){day, wrong / 3600, wrong / 60 % 60, wrong % 60};
                RtcCalcTimeDifference(&now, &sSave.localTimeOffset, &gLocalTime);
                local = Total(gLocalTime);
                sSave.lastBerryTreeUpdate = gLocalTime;
                berries = 0;
                assert(CtrGame_SetLocalTimeToConsole());
                RtcCalcTimeDifference(&now, &after, &sSave.localTimeOffset);
                assert(Total(after) == Total(gLocalTime));
                assert(after.days >= 0);
                assert(after.hours * 3600 + after.minutes * 60 + after.seconds == console);
                assert(abs(Total(after) - local) <= (day == 0 ? 86400 : 43200));
                assert(Total(after) - Total(sSave.lastBerryTreeUpdate) == berries);
            }
    /* Two hours ahead, the report's: exactly two hours back, the same day. */
    sSeconds = 15 * 3600;
    RtcGetInfo(&now);
    gLocalTime = (struct Time){40, 17, 0, 0};
    RtcCalcTimeDifference(&now, &sSave.localTimeOffset, &gLocalTime);
    sSave.lastBerryTreeUpdate = (struct Time){40, 16, 30, 0};
    assert(CtrGame_SetLocalTimeToConsole());
    assert(gLocalTime.days == 40 && gLocalTime.hours == 15 && gLocalTime.minutes == 0);
    assert(Total(gLocalTime) - Total(sSave.lastBerryTreeUpdate) == 1800);
    /* Unset in the bedroom, or no clock: nothing of the save changes. */
    sSave.localTimeOffset = (struct Time){1, 2, 3, 4};
    sSet = false;
    assert(CtrGame_SetLocalTimeToConsole() && Total(sSave.localTimeOffset) == Total((struct Time){1, 2, 3, 4}));
    sSet = true;
    sError = 0x10;
    assert(!CtrGame_SetLocalTimeToConsole() && Total(sSave.localTimeOffset) == Total((struct Time){1, 2, 3, 4}));
    Hands(&h, &m, &p, &ma, &ha);
    assert(h == 10 && m == 0 && p == PERIOD_AM && ma == 0 && ha == 300);
    /* The bedroom's clock starts at the console's time. */
    sError = 0;
    sSeconds = 20 * 3600 + 47 * 60 + 9;
    Hands(&h, &m, &p, &ma, &ha);
    assert(h == 20 && m == 47 && p == PERIOD_PM && ma == 47 * 6 && ha == 8 * 30 + 4 * 5);
    puts("PASS local clock: on the console's hour from any other, berries kept, the bedroom's clock starts at it");
    return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix="local-clock-") as directory:
        harness = Path(directory) / "test.c"
        harness.write_text(source)
        subprocess.run([args.cc, "-std=gnu99", "-O1", "-Wall", "-Wno-unused-function", "-Werror", str(harness),
                        "-o", str(Path(directory) / "test")], check=True)
        subprocess.run([str(Path(directory) / "test")], check=True)


if __name__ == "__main__":
    main()
