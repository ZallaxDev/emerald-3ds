/* Host-only static inspection of server definitions, using the pinned
 * rcheevos parser and its actual memory-read representation. No networking,
 * gameplay emulation, unlocks, or copied achievement rules. */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rc_api_runtime.h"
#include "rc_consoles.h"
#include "rc_error.h"
#include "rc_internal.h"

#define MAX_BODY (4u * 1024u * 1024u)
#define MAX_DEFINITION 65536u
#define MAX_TRIGGER (8u * 1024u * 1024u)

static unsigned Width(uint8_t size)
{
    switch (rc_memref_shared_size(size)) {
    case RC_MEMSIZE_8_BITS: return 1;
    case RC_MEMSIZE_16_BITS: return 2;
    case RC_MEMSIZE_32_BITS: return 4;
    default: return 0;
    }
}

/* The public parser accepts a valid prefix. Require the entire expression
 * to be parsed, using the same pinned internal preparse mechanism. */
static int ExactSize(const char *definition)
{
    rc_trigger_with_memrefs_t *trigger;
    rc_preparse_state_t preparse;
    const char *cursor = definition;
    int size;
    if (!definition || !*definition || strlen(definition) > MAX_DEFINITION)
        return -1;
    rc_init_preparse_state(&preparse);
    trigger = RC_ALLOC(rc_trigger_with_memrefs_t, &preparse.parse);
    rc_parse_trigger_internal(&trigger->trigger, &cursor, &preparse.parse);
    if (preparse.parse.offset >= 0 && *cursor == '\0')
        rc_preparse_alloc_memrefs(NULL, &preparse);
    else
        preparse.parse.offset = RC_INVALID_STATE;
    size = preparse.parse.offset;
    rc_destroy_preparse_state(&preparse);
    return size;
}

static void Scan(const rc_api_achievement_set_definition_t *set,
                 const rc_api_achievement_definition_t *achievement)
{
    const char *definition = achievement->definition;
    uint32_t id = achievement->id;
    uint32_t sid = set->id;
    int size = ExactSize(definition);
    printf("A\t%" PRIu32 "\t%" PRIu32 "\t%" PRIu32 "\n", sid, id, achievement->category);
    if (size <= 0 || (unsigned)size > MAX_TRIGGER) goto error;
    void *buffer = malloc((size_t)size);
    if (!buffer) goto error;
    rc_trigger_t *trigger = rc_parse_trigger(buffer, definition, NULL, 0);
    if (!trigger || !trigger->has_memrefs) {
        free(buffer);
        goto error;
    }
    const rc_trigger_with_memrefs_t *parsed = (const rc_trigger_with_memrefs_t *)trigger;
    for (const rc_memref_list_t *list = &parsed->memrefs.memrefs; list; list = list->next) {
        for (uint16_t i = 0; i < list->count; ++i) {
            const rc_memref_t *ref = &list->items[i];
            unsigned width = Width(ref->value.size);
            if (!width || ref->value.memref_type != RC_MEMREF_TYPE_MEMREF) {
                printf("E\t%" PRIu32 "\t%" PRIu32 "\n", sid, id);
                continue;
            }
            printf("D\t%" PRIu32 "\t%" PRIu32 "\t%08" PRIx32 "\t%u\n",
                   sid, id, ref->address, width);
        }
    }
    for (const rc_modified_memref_list_t *list = &parsed->memrefs.modified_memrefs; list; list = list->next) {
        for (uint16_t i = 0; i < list->count; ++i) {
            const rc_modified_memref_t *ref = &list->items[i];
            /* Arithmetic modified refs are not new memory reads. Their base
             * direct reads are listed above. Indirect targets are runtime
             * addresses, never treated as a static range. */
            if (ref->modifier_type == RC_OPERATOR_INDIRECT_READ) {
                unsigned width = Width(ref->memref.value.size);
                if (!width)
                    printf("E\t%" PRIu32 "\t%" PRIu32 "\n", sid, id);
                else
                    printf("I\t%" PRIu32 "\t%" PRIu32 "\t%u\n", sid, id, width);
            }
        }
    }
    free(buffer);
    return;
error:
    printf("E\t%" PRIu32 "\t%" PRIu32 "\n", sid, id);
}

int main(void)
{
    char *body = malloc(MAX_BODY + 1u);
    if (!body) return 2;
    size_t length = fread(body, 1, MAX_BODY + 1u, stdin);
    if (!length || length > MAX_BODY || ferror(stdin) || memchr(body, 0, length)) {
        fputs("Invalid or oversized set input\n", stderr);
        free(body);
        return 2;
    }
    body[length] = 0;
    const rc_api_server_response_t api = {body, length, 200};
    rc_api_fetch_game_sets_response_t set = {0};
    int rc = rc_api_process_fetch_game_sets_server_response(&set, &api);
    if (rc != RC_OK || !set.response.succeeded || set.console_id != RC_CONSOLE_GAMEBOY_ADVANCE ||
        !set.id || !set.num_sets) {
        fputs("Invalid successful GBA achievementsets response\n", stderr);
        rc_api_destroy_fetch_game_sets_response(&set);
        free(body);
        return 2;
    }
    printf("G\t%" PRIu32 "\t%" PRIu32 "\n", set.id, set.console_id);
    for (uint32_t s = 0; s < set.num_sets; ++s) {
        const rc_api_achievement_set_definition_t *subset = &set.sets[s];
        printf("S\t%" PRIu32 "\t%" PRIu32 "\t%u\t%" PRIu32 "\n",
               subset->id, subset->game_id, (unsigned)subset->type, subset->num_achievements);
        for (uint32_t i = 0; i < subset->num_achievements; ++i)
            Scan(subset, &subset->achievements[i]);
    }
    rc_api_destroy_fetch_game_sets_response(&set);
    free(body);
    return ferror(stdout) ? 2 : 0;
}
