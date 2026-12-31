/* Chromilla AuBL Ad & Tracker Blocker (binary-compatible with Milla's AuBL v1
 * 48-bit sorted domain hash lists + built-in default ad/tracker blocklist). */
#ifndef CHROMILLA_OS9_BLOCKLIST_H
#define CHROMILLA_OS9_BLOCKLIST_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Os9BlocklistStats {
    uint32_t enabled;
    uint32_t checked;
    uint32_t blocked;
    uint32_t custom_lists;
    uint32_t total_entries;
} Os9BlocklistStats;

/* Initialize blocker and attempt to load optional local .aubl files (e.g., "blocklist.aubl"). */
void os9_blocklist_init(void);
void os9_blocklist_shutdown(void);

void os9_blocklist_set_enabled(int enabled);
int os9_blocklist_is_enabled(void);

/* Load a Milla-compatible AuBL v1 compiled binary list from disk into TempMem.
 * Returns 0 on success, <0 on error. */
int os9_blocklist_load_aubl_file(const char *path);

/* Returns 1 if request to `target_host` (as a subresource of `page_host`) should be blocked.
 * Never blocks top-level navigations (`is_main_frame != 0`) or first-party same-site hosts. */
int os9_blocklist_should_block(const char *target_host, const char *page_host, int is_main_frame);

void os9_blocklist_get_stats(Os9BlocklistStats *out);

#ifdef __cplusplus
}
#endif

#endif /* CHROMILLA_OS9_BLOCKLIST_H */
