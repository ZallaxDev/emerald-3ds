#include "3ds_ra_preview.h"
#include "3ds_ra_protocol.h"
#include "rc_api_runtime.h"
#include "rc_runtime_types.h"
#include "rc_error.h"
#include "rc_consoles.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define VALIDATOR_COUNT 512u
#define VALIDATOR_BYTES (3u * 1024u * 1024u)
#define VALIDATOR_RULE_BYTES 65536u
#define CACHE_COUNT 2048u
#define CACHE_PROBES 8u
#define PAGE_SHIFT 8u
#define PAGE_COUNT (CTR_RA_MEMORY_SIZE >> PAGE_SHIFT)
#define PAGE_BYTES (1u << PAGE_SHIFT)
typedef struct {
    const uint8_t *bytes; /* first reviewed byte in this page */
    uint16_t first, end; /* half-open local offsets; end may span next page */
} FramePage;

typedef struct {
    uint32_t id;
    char *definition;
    void *buffer;
    rc_trigger_t *trigger;
    uint8_t accountUnlocked;
    bool accountKnown, active, clean, verified, needsReset, definitionSeen;
} Validator;

typedef struct {
    uint32_t generation, address;
    uint8_t width, readable, bytes[4];
} FrameRead;

typedef struct PendingDefinitionResponse {
    struct PendingDefinitionResponse *next;
    struct CtrRaPreview *owner;
    rc_client_server_callback_t callback;
    void *callbackData;
    uint32_t epoch;
} PendingDefinitionResponse;

struct CtrRaPreview {
    rc_client_t *client;
    const CtrRaMemory *map;
    CtrRaTransport transport;
    void *transportData;
    CtrRaPreviewEvent event;
    void *userdata;
    CtrRaDeniedRead denied[128];
    size_t numDenied;
    bool deniedOverflow;
    Validator validators[VALIDATOR_COUNT];
    size_t validatorCount, validatorBytes;
    FrameRead cache[CACHE_COUNT];
    FramePage pages[PAGE_COUNT];
    bool pageIndexValid;
    uint32_t generation, epoch;
    bool cacheActive, loaded, loading, paused;
    PendingDefinitionResponse *pending;
    rc_client_callback_t loadCompleted;
    void *loadData;
};

static void RecordDenied(CtrRaPreview *p, uint32_t address, uint32_t size)
{
    for (size_t i = 0; i < p->numDenied; ++i)
        if (p->denied[i].address == address && p->denied[i].size == size)
            return;
    if (p->numDenied == sizeof(p->denied) / sizeof(p->denied[0]))
        p->deniedOverflow = true;
    else
        p->denied[p->numDenied++] = (CtrRaDeniedRead){address, size};
}

/* Index reviewed regions by 256-byte guest page, rebuilt from the
 * current game-thread map before each evaluation. An entry identifies
 * exactly one region, or is marked complex if multiple regions share
 * the page. Bounds checks remain per read; gaps and cross-region reads
 * still go through the original checked memory API. No guest RAM is
 * copied or invented. */
static void BuildPageIndex(CtrRaPreview *p)
{
    p->pageIndexValid = false;
    memset(p->pages, 0, sizeof(p->pages));
    if (p->map->count > CTR_RA_MAX_REGIONS) return;
    for (size_t i = 0; i < p->map->count; ++i) {
        const CtrRaRegion *r = &p->map->regions[i];
        if (!r->bytes || !r->size || r->address >= CTR_RA_MEMORY_SIZE
            || r->size > CTR_RA_MEMORY_SIZE - r->address) return;
        uint32_t first = r->address >> PAGE_SHIFT;
        uint32_t last = (r->address + r->size - 1) >> PAGE_SHIFT;
        for (uint32_t page = first; page <= last; ++page) {
            FramePage *entry = &p->pages[page];
            if (entry->end) {
                /* Any overlap in a guest page requires the checked path.
                 * A nonzero end with NULL bytes remains complex. */
                entry->bytes = NULL;
                continue;
            }
            uint32_t base = page << PAGE_SHIFT;
            uint32_t firstByte = r->address > base ? r->address : base;
            uint32_t end = r->address + r->size - base;
            entry->bytes = r->bytes + (firstByte - r->address);
            entry->first = (uint16_t)(firstByte - base);
            entry->end = (uint16_t)(end > PAGE_BYTES + 3u ? PAGE_BYTES + 3u : end);
        }
    }
    p->pageIndexValid = true;
}

static const uint8_t *FramePointer(const CtrRaPreview *p, uint32_t address, uint32_t size)
{
    if (!p->cacheActive || !p->pageIndexValid || !size || size > 4
        || address >= CTR_RA_MEMORY_SIZE
        || size > CTR_RA_MEMORY_SIZE - address) return NULL;
    const FramePage *entry = &p->pages[address >> PAGE_SHIFT];
    uint32_t offset = address & (PAGE_BYTES - 1u);
    if (!entry->bytes || offset < entry->first || offset >= entry->end
        || size > entry->end - offset) return NULL;
    return entry->bytes + (offset - entry->first);
}

/* A game-thread frame has a stable map. Sharing bounded raw read results
 * across the spectator client and all isolated evaluators avoids repeatedly
 * searching the reviewed spans for the same address. Failed reads cache only
 * a failure, never invented bytes. No result is retained across frames. */
static uint32_t CachedRead(CtrRaPreview *p, uint32_t address, uint8_t *buffer, uint32_t size)
{
    const uint8_t *direct = FramePointer(p, address, size);
    if (direct) {
        memcpy(buffer, direct, size);
        return size;
    }
    FrameRead *empty = NULL;
    if (p->cacheActive && size > 0 && size <= 4) {
        uint32_t index = (address * UINT32_C(2654435761) ^ size) & (CACHE_COUNT - 1);
        for (unsigned i = 0; i < CACHE_PROBES; ++i) {
            FrameRead *entry = &p->cache[(index + i) & (CACHE_COUNT - 1)];
            if (entry->generation != p->generation) {
                empty = entry;
                break;
            }
            if (entry->address == address && entry->width == size) {
                if (!entry->readable) return 0;
                memcpy(buffer, entry->bytes, size);
                return size;
            }
        }
    }
    uint32_t read = CtrRaMemory_Read(p->map, address, buffer, size);
    if (read != size)
        RecordDenied(p, address, size);
    if (empty) {
        empty->generation = p->generation;
        empty->address = address;
        empty->width = (uint8_t)size;
        empty->readable = (uint8_t)(read == size);
        if (read == size) memcpy(empty->bytes, buffer, size);
    }
    return read;
}

static uint32_t RC_CCONV Read(uint32_t address, uint8_t *buffer, uint32_t size, rc_client_t *client)
{
    return CachedRead(rc_client_get_userdata(client), address, buffer, size);
}

typedef struct { CtrRaPreview *preview; bool denied; } RuleRead;
static uint32_t RC_CCONV RulePeek(uint32_t address, uint32_t size, void *userdata)
{
    RuleRead *r = userdata;
    uint8_t bytes[4];
    const uint8_t *direct = FramePointer(r->preview, address, size);
    if (direct) {
        /* Guest byte order is little endian; no unaligned word loads. */
        switch (size) {
        case 1: return direct[0];
        case 2: return (uint32_t)direct[0] | (uint32_t)direct[1] << 8;
        case 3: return (uint32_t)direct[0] | (uint32_t)direct[1] << 8 | (uint32_t)direct[2] << 16;
        case 4: return (uint32_t)direct[0] | (uint32_t)direct[1] << 8 |
                       (uint32_t)direct[2] << 16 | (uint32_t)direct[3] << 24;
        default: break;
        }
    }
    uint32_t value = 0;
    if (!size || size > sizeof(bytes)
        || CachedRead(r->preview, address, bytes, size) != size) {
        r->denied = true;
        return 0;
    }
    for (uint32_t i = 0; i < size; ++i)
        value |= (uint32_t)bytes[i] << (8*i);
    return value;
}

static void ClearValidators(CtrRaPreview *p)
{
    for (size_t i = 0; i < p->validatorCount; ++i) {
        free(p->validators[i].definition);
        free(p->validators[i].buffer);
    }
    memset(p->validators, 0, sizeof(p->validators));
    p->validatorCount = p->validatorBytes = 0;
    p->loaded = false;
    p->paused = false;
}

static Validator *FindValidator(CtrRaPreview *p, uint32_t id, bool create)
{
    for (size_t i = 0; i < p->validatorCount; ++i)
        if (p->validators[i].id == id) return &p->validators[i];
    if (!create || !id || p->validatorCount == VALIDATOR_COUNT) return NULL;
    Validator *v = &p->validators[p->validatorCount++];
    v->id = id;
    return v;
}

static void BuildValidators(CtrRaPreview *p, const rc_api_server_response_t *server)
{
    rc_api_fetch_game_sets_response_t response;
    memset(&response, 0, sizeof(response));
    if (rc_api_process_fetch_game_sets_server_response(&response, server) != RC_OK
        || !response.response.succeeded || response.console_id != RC_CONSOLE_GAMEBOY_ADVANCE) {
        rc_api_destroy_fetch_game_sets_response(&response);
        return;
    }
    for (uint32_t i = 0; i < response.num_sets; ++i) {
        const rc_api_achievement_set_definition_t *set = &response.sets[i];
        for (uint32_t j = 0; j < set->num_achievements; ++j) {
            const rc_api_achievement_definition_t *a = &set->achievements[j];
            if (a->category != RC_ACHIEVEMENT_CATEGORY_CORE) continue;
            /* Keep account metadata for even the explicitly local-only
             * rules and unsupported definitions. No rule is rewritten. */
            Validator *v = FindValidator(p, a->id, true);
            if (!v) continue;
            /* Conflicting or repeated IDs are not safe to correlate with
             * account metadata. Keep the row but withhold its preview. */
            if (v->definitionSeen) {
                free(v->buffer); free(v->definition);
                v->buffer = NULL; v->definition = NULL; v->trigger = NULL;
                continue;
            }
            v->definitionSeen = true;
            if (!a->definition || a->id >= 101000001 || a->id == 537238 || a->id == 537239)
                continue;
            size_t len = strnlen(a->definition, VALIDATOR_RULE_BYTES);
            if (!len || len == VALIDATOR_RULE_BYTES) continue;
            int size = rc_trigger_size(a->definition);
            if (size <= 0 || (size_t)size + len + 1 > VALIDATOR_BYTES - p->validatorBytes)
                continue;
            v->buffer = malloc((size_t)size);
            v->definition = malloc(len + 1);
            if (v->buffer && v->definition) {
                memcpy(v->definition, a->definition, len + 1);
                v->trigger = rc_parse_trigger(v->buffer, v->definition, NULL, 0);
            }
            if (!v->trigger) {
                free(v->buffer); free(v->definition);
                v->buffer = NULL; v->definition = NULL;
                continue;
            }
            p->validatorBytes += (size_t)size + len + 1;
        }
    }
    rc_api_destroy_fetch_game_sets_response(&response);
}

static void RC_CCONV DefinitionResponse(const rc_api_server_response_t *response, void *data)
{
    PendingDefinitionResponse *pending = data;
    CtrRaPreview *p = pending->owner;
    if (p) {
        PendingDefinitionResponse **link = &p->pending;
        while (*link && *link != pending) link = &(*link)->next;
        if (*link) *link = pending->next;
        if (p->epoch == pending->epoch && p->loading)
            BuildValidators(p, response);
    }
    /* Preserve the original response and callback; this does not alter
     * server-supplied definitions or account state. */
    rc_client_server_callback_t callback = pending->callback;
    void *callbackData = pending->callbackData;
    free(pending);
    callback(response, callbackData);
}

static bool Allowed(const rc_api_request_t *request)
{
    return request && request->url && !strcmp(request->url, CTR_RA_URL) &&
        request->content_type &&
        !strcmp(request->content_type, "application/x-www-form-urlencoded") &&
        CtrRaProtocol_PostAllowed(request->post_data);
}

static void RC_CCONV Server(const rc_api_request_t *request, rc_client_server_callback_t callback,
                           void *callbackData, rc_client_t *client)
{
    CtrRaPreview *p = rc_client_get_userdata(client);
    if (Allowed(request)) {
        if (!strncmp(request->post_data, "r=achievementsets&", 18)) {
            PendingDefinitionResponse *pending = calloc(1, sizeof(*pending));
            if (pending) {
                pending->owner = p;
                pending->callback = callback;
                pending->callbackData = callbackData;
                pending->epoch = p->epoch;
                pending->next = p->pending;
                p->pending = pending;
                p->transport(request, DefinitionResponse, pending, p->transportData);
                return;
            }
        }
        p->transport(request, callback, callbackData, p->transportData);
    } else {
        const rc_api_server_response_t denied = {"Preview request disallowed", sizeof("Preview request disallowed") - 1,
                                                RC_API_SERVER_RESPONSE_CLIENT_ERROR};
        callback(&denied, callbackData);
    }
}

static void RC_CCONV Event(const rc_client_event_t *event, rc_client_t *client)
{
    /* No unchecked rc_client notification is surfaced. Its pointer-chain
     * reader can return zero without calling our read callback. */
    (void)event;
    (void)client;
}

static void RC_CCONV Loaded(int result, const char *message, rc_client_t *client, void *userdata)
{
    CtrRaPreview *p = userdata;
    p->loaded = result == RC_OK;
    p->loading = false;
    if (p->loaded) {
        rc_client_achievement_list_t *list = rc_client_create_achievement_list(
            client, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_PROGRESS);
        if (list) {
            for (uint32_t b = 0; b < list->num_buckets; ++b) {
                const rc_client_achievement_bucket_t *bucket = &list->buckets[b];
                for (uint32_t i = 0; i < bucket->num_achievements; ++i) {
                    const rc_client_achievement_t *a = bucket->achievements[i];
                    Validator *v = FindValidator(p, a->id, true);
                    if (!v) continue;
                    v->accountKnown = true;
                    /* Spectator metadata is not authenticated earned history.
                     * Only the session's explicit read-only history response
                     * may set verified prior credit. */
                    v->accountUnlocked = 0;
                    v->active = v->trigger && a->state != RC_CLIENT_ACHIEVEMENT_STATE_DISABLED;
                }
            }
            rc_client_destroy_achievement_list(list);
        }
    }
    rc_client_callback_t completed = p->loadCompleted;
    void *data = p->loadData;
    p->loadCompleted = NULL;
    p->loadData = NULL;
    if (completed) completed(result, message, client, data);
}

static void ValidateFrame(CtrRaPreview *p)
{
    for (size_t i = 0; i < p->validatorCount; ++i) {
        Validator *v = &p->validators[i];
        if (!v->active || v->verified || !v->trigger) continue;
        if (v->needsReset) rc_reset_trigger(v->trigger);
        RuleRead read = {p, false};
        int state = rc_evaluate_trigger(v->trigger, RulePeek, &read, NULL);
        if (read.denied) {
            v->clean = false;
            v->needsReset = true;
            continue;
        }
        if (v->needsReset) {
            /* Reparse on the first wholly readable frame, with no retained
             * memref history/hits from an invalid read. The fresh baseline
             * can never announce an unlock on recovery itself. */
            v->trigger = rc_parse_trigger(v->buffer, v->definition, NULL, 0);
            if (!v->trigger) { v->active = false; continue; }
            read.denied = false;
            rc_evaluate_trigger(v->trigger, RulePeek, &read, NULL);
            v->needsReset = read.denied;
            v->clean = !read.denied;
            continue;
        }
        v->clean = true;
        if (state == RC_TRIGGER_STATE_TRIGGERED) {
            if (!CtrRaMemory_PreviewNoticeAllowed(p->map, v->id)) {
                v->clean = false;
                v->needsReset = true;
                continue;
            }
            v->verified = true;
            if (p->event) {
                const rc_client_achievement_t *a = rc_client_get_achievement_info(p->client, v->id);
                if (a) p->event(v->id, a->title, p->userdata);
            }
        }
    }
}

CtrRaPreview *CtrRaPreview_Create(const CtrRaMemory *map, CtrRaTransport transport,
                                 void *transportData, CtrRaPreviewEvent event, void *userdata)
{
    if (!map || !transport) return NULL;
    CtrRaPreview *p = calloc(1, sizeof(*p));
    if (!p) return NULL;
    p->client = rc_client_create(Read, Server);
    if (!p->client) { free(p); return NULL; }
    rc_client_set_hardcore_enabled(p->client, 0);
    rc_client_set_spectator_mode_enabled(p->client, 1);
    p->map = map;
    p->transport = transport;
    p->transportData = transportData;
    p->event = event;
    p->userdata = userdata;
    rc_client_set_userdata(p->client, p);
    rc_client_set_event_handler(p->client, Event);
    rc_client_set_allow_background_memory_reads(p->client, 0);
    return p;
}

void CtrRaPreview_Destroy(CtrRaPreview *p)
{
    if (!p) return;
    for (PendingDefinitionResponse *pending = p->pending; pending; pending = pending->next)
        pending->owner = NULL;
    ClearValidators(p);
    rc_client_destroy(p->client);
    free(p);
}

void CtrRaPreview_Login(CtrRaPreview *p, const char *username, const char *password,
                       rc_client_callback_t completed, void *userdata)
{
    if (p) rc_client_begin_login_with_password(p->client, username, password, completed, userdata);
}

void CtrRaPreview_LoginToken(CtrRaPreview *p, const char *username, const char *token,
                            rc_client_callback_t completed, void *userdata)
{
    if (p) rc_client_begin_login_with_token(p->client, username, token, completed, userdata);
}

bool CtrRaPreview_Load(CtrRaPreview *p, const char *hash,
                       rc_client_callback_t completed, void *userdata)
{
    if (!p || p->loading || !p->map->valid || !p->map->count || !hash ||
        strlen(hash) != 32 || strspn(hash, "0123456789abcdefABCDEF") != 32)
        return false;
    ClearValidators(p);
    ++p->epoch;
    p->loading = true;
    p->loadCompleted = completed;
    p->loadData = userdata;
    rc_client_begin_load_game(p->client, hash, Loaded, p);
    return true;
}

void CtrRaPreview_Discontinuity(CtrRaPreview *p)
{
    if (!p) return;
    for (size_t i = 0; i < p->validatorCount; ++i) {
        p->validators[i].needsReset = true;
        p->validators[i].clean = false;
    }
}

void CtrRaPreview_ResetProgress(CtrRaPreview *p)
{
    if (!p) return;
    CtrRaPreview_Discontinuity(p);
    for (size_t i = 0; i < p->validatorCount; ++i)
        p->validators[i].verified = false;
}

void CtrRaPreview_PauseEvaluation(CtrRaPreview *p, bool paused)
{
    if (!p || p->paused == paused) return;
    p->paused = paused;
    CtrRaPreview_Discontinuity(p);
}

void CtrRaPreview_MarkEarned(CtrRaPreview *p, uint32_t id, uint8_t mode)
{
    if (!p || !p->loaded || !mode ||
        (mode & ~RC_CLIENT_ACHIEVEMENT_UNLOCKED_BOTH)) return;
    Validator *v = FindValidator(p,id,false);
    if (!v || !v->accountKnown) return;
    v->accountUnlocked |= mode;
    v->active = v->verified = v->clean = false;
}

void CtrRaPreview_Frame(CtrRaPreview *p)
{
    if (!p) return;
    if (p->map->valid && p->map->count) {
        if (++p->generation == 0) {
            memset(p->cache, 0, sizeof(p->cache));
            p->generation = 1;
        }
        BuildPageIndex(p);
        p->cacheActive = true;
        /* The spectator client is needed for authenticated fetch, initial
         * memory validation and account/list metadata. After load, one
         * isolated evaluator owns preview progress; running rc_client's
         * unvalidated gameplay evaluator as well would double work and
         * let a false pointer result mutate its in-memory unlock buckets.
         * Idle continues servicing callbacks without evaluating gameplay. */
        if (p->loaded)
            rc_client_idle(p->client);
        else
            rc_client_do_frame(p->client);
        if (p->loaded && !p->paused) ValidateFrame(p);
        p->cacheActive = false;
    } else {
        /* No rule may carry partial trigger history across an unreadable
         * frame or a state discontinuity. */
        CtrRaPreview_Discontinuity(p);
        /* rc_client_idle may activate a fetched game and validate its
         * addresses. Defer activation until a readable frame: otherwise
         * an applet/suspend during fetch permanently disables valid rules.
         * The session still pumps the network queue independently. */
        if (p->loaded) rc_client_idle(p->client);
    }
}

const rc_client_user_t *CtrRaPreview_User(const CtrRaPreview *p)
{
    return p ? rc_client_get_user_info(p->client) : NULL;
}

rc_client_achievement_list_t *CtrRaPreview_List(CtrRaPreview *p)
{
    return p ? rc_client_create_achievement_list(p->client,
        RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_PROGRESS) : NULL;
}

bool CtrRaPreview_RuleStatus(CtrRaPreview *p, uint32_t id, CtrRaRuleStatus *out)
{
    if (!p || !out) return false;
    memset(out, 0, sizeof(*out));
    Validator *v = FindValidator(p, id, false);
    if (!v || !v->accountKnown) return false;
    out->accountUnlocked = v->accountUnlocked;
    out->available = v->active;
    out->verified = v->verified;
    if (v->active && v->clean && v->trigger && !v->verified &&
        v->trigger->measured_target && v->trigger->measured_value <= v->trigger->measured_target &&
        v->trigger->measured_value != UINT32_MAX) {
        unsigned value = v->trigger->measured_value;
        unsigned target = v->trigger->measured_target;
        if (v->trigger->measured_as_percent)
            snprintf(out->progress, sizeof(out->progress), "%u%%",
                     (unsigned)((uint64_t)value * 100 / target));
        else
            snprintf(out->progress, sizeof(out->progress), "%u/%u", value, target);
    }
    return true;
}

size_t CtrRaPreview_Denied(const CtrRaPreview *p, CtrRaDeniedRead *out,
                           size_t capacity, bool *overflow)
{
    if (overflow) *overflow = p && p->deniedOverflow;
    if (!p) return 0;
    if (out && capacity) {
        size_t n = p->numDenied < capacity ? p->numDenied : capacity;
        memcpy(out, p->denied, n * sizeof(*out));
    }
    return p->numDenied;
}

