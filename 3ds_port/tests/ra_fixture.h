#ifndef CTR_RA_FIXTURE_H
#define CTR_RA_FIXTURE_H
static const char fakeHash[] = "0123456789abcdef0123456789abcdef";
static const char fakeSet[] =
    "{\"Success\":true,\"GameId\":999999,\"Title\":\"Fixture\",\"ConsoleId\":5,"
    "\"ImageIconUrl\":\"https://example.invalid/icon.png\","
    "\"RichPresenceGameId\":999999,\"RichPresencePatch\":\"\",\"Sets\":[{"
    "\"AchievementSetId\":111,\"GameId\":999999,\"Title\":null,\"Type\":\"core\","
    "\"ImageIconUrl\":\"https://example.invalid/icon.png\",\"Achievements\":["
    "{\"ID\":1,\"Title\":\"Direct fixture\",\"Description\":\"Test\",\"Flags\":3,\"Points\":1,"
    "\"MemAddr\":\"0xH008010=7\",\"Author\":\"Fixture\",\"BadgeName\":\"00001\",\"Created\":1,\"Modified\":1},"
    "{\"ID\":2,\"Title\":\"Pointer fixture\",\"Description\":\"Test\",\"Flags\":3,\"Points\":1,"
    "\"MemAddr\":\"I:0xX000020-33521664_0xH000000=9\",\"Author\":\"Fixture\",\"BadgeName\":\"00002\",\"Created\":1,\"Modified\":1},"
    "{\"ID\":3,\"Title\":\"Unknown fixture\",\"Description\":\"Test\",\"Flags\":3,\"Points\":1,"
    "\"MemAddr\":\"0xH048000=0\",\"Author\":\"Fixture\",\"BadgeName\":\"00003\",\"Created\":1,\"Modified\":1}],"
    "\"Leaderboards\":[]}]}";

#endif
