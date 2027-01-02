#ifndef CTR_DATA_PATHS_H
#define CTR_DATA_PATHS_H
/* Developer preview must never read or write the ordinary installation's
 * save, settings, logs or encrypted vault. No runtime path override. */
#ifdef CTR_RA_PREVIEW
#define CTR_DATA_DISPLAY_DIR "/3ds/emerald3ds-ra-preview"
#define CTR_DATA_LEGACY_SAVE_MIGRATION 0
#define CTR_DATA_PACK_HINT_SEPARATOR "\n"
#else
#define CTR_DATA_DISPLAY_DIR "/3ds/emerald3ds"
#define CTR_DATA_LEGACY_SAVE_MIGRATION 1
#define CTR_DATA_PACK_HINT_SEPARATOR " "
#endif
#define CTR_DATA_DIR_PATH "sdmc:" CTR_DATA_DISPLAY_DIR
#define CTR_DATA_DIR CTR_DATA_DIR_PATH "/"
#define CTR_DATA_DISPLAY_PAK CTR_DATA_DISPLAY_DIR "/emerald3ds.pak"
#endif
