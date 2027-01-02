#ifndef CTR_RA_PROTOCOL_H
#define CTR_RA_PROTOCOL_H
/* The pinned rcheevos URL-encoded forms are deliberately narrow. A prefix
 * alone would accept an appended second action (or encoded parameter key).
 * Match the full shape at each preview/queue/HTTP boundary. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define CTR_RA_POST_MAX 8192u
#define CTR_RA_URL "https://retroachievements.org/dorequest.php"

static inline bool CtrRaProtocol_Hex(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

/* Consume one nonempty canonical form value without decoding credentials.
 * Only the pinned encoder's unreserved characters, + and %HH are valid.
 * Encoded delimiters inside values (e.g. password "&") remain permitted. */
static inline bool CtrRaProtocol_Value(const char **cursor, char key)
{
    const char *p = *cursor;
    if (p[0] != '&' || p[1] != key || p[2] != '=') return false;
    p += 3;
    const char *start = p;
    while (*p && *p != '&') {
        char c = *p++;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
            c == '~' || c == '+') continue;
        if (c != '%' || !CtrRaProtocol_Hex(p[0]) || !CtrRaProtocol_Hex(p[1]) ||
            (p[0] == '0' && p[1] == '0')) return false;
        p += 2;
    }
    if (p == start) return false;
    *cursor = p;
    return true;
}

static inline bool CtrRaProtocol_GameId(const char **cursor)
{
    const char *p = *cursor;
    if (strncmp(p,"&g=",3)) return false;
    p += 3;
    uint32_t value = 0;
    unsigned digits = 0;
    while (*p >= '0' && *p <= '9') {
        unsigned digit = (unsigned)(*p++ - '0');
        if (++digits > 10 || value > (UINT32_MAX - digit) / 10u) return false;
        value = value * 10u + digit;
    }
    if (!digits || !value) return false;
    *cursor = p;
    return true;
}

static inline bool CtrRaProtocol_PostAllowed(const char *post)
{
    if (!post || !*post || strnlen(post, CTR_RA_POST_MAX + 1) > CTR_RA_POST_MAX)
        return false;
    const char *p;
    if (!strncmp(post, "r=login2&", 9)) {
        p = post + 8;
        return CtrRaProtocol_Value(&p,'u') &&
            (CtrRaProtocol_Value(&p,'p') || CtrRaProtocol_Value(&p,'t')) && !*p;
    }
    if (!strncmp(post, "r=achievementsets&", 18)) {
        p = post + 17;
        if (!CtrRaProtocol_Value(&p,'u') || !CtrRaProtocol_Value(&p,'t')) return false;
        if (!strncmp(p,"&m=",3)) {
            p += 3;
            return strlen(p) == 32 && strspn(p,"0123456789abcdefABCDEF") == 32;
        }
        return CtrRaProtocol_GameId(&p) && !*p;
    }
    /* Explicit read-only user unlock history. Exactly one game and one
     * mode from the pinned encoder; never a play session or award. */
    if (!strncmp(post,"r=unlocks&",10)) {
        p = post + 9;
        return CtrRaProtocol_Value(&p,'u') && CtrRaProtocol_Value(&p,'t') &&
            CtrRaProtocol_GameId(&p) && (!strcmp(p,"&h=0") || !strcmp(p,"&h=1"));
    }
    return false;
}
#endif
