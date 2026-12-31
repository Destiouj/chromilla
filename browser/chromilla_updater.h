/* Classic Mac OS 9 in-app GitHub Releases updater for Chromilla.
 * Streams MacBinary II/III (.bin) directly into a runnable "Chromilla New"
 * application (both data and resource forks) with zero extra dependencies. */
#ifndef CHROMILLA_UPDATER_H
#define CHROMILLA_UPDATER_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ChromillaUpdater ChromillaUpdater;

typedef void (*ChromillaUpdaterStatusFn)(void *ctx, const char *status, double progress, int active);
typedef void (*ChromillaUpdaterLogFn)(void *ctx, const char *line);

ChromillaUpdater *chromilla_updater_create(
    const char *current_sha,
    void *ctx,
    ChromillaUpdaterStatusFn on_status,
    ChromillaUpdaterLogFn on_log);

void chromilla_updater_destroy(ChromillaUpdater *u);

/* Start async update check against GitHub Releases (auto-downloads if newer). */
void chromilla_updater_check(ChromillaUpdater *u);

/* Cancel an in-progress check or download. */
void chromilla_updater_cancel(ChromillaUpdater *u);

/* Returns 1 if an update check or download is currently running. */
int chromilla_updater_is_active(const ChromillaUpdater *u);

#ifdef __cplusplus
}
#endif

#endif /* CHROMILLA_UPDATER_H */
