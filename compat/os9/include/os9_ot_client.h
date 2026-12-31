/* Shared single TN1173 Open Transport application client record.
 * Classic Mac OS 9 Open Transport expects ONE InitOpenTransportPriv(kOtInitApplication)
 * per process; calling it separately in os9_http_log and os9_net corrupts OT teardown
 * and crashes Mac OS 9 on quit / ExitToShell. */
#ifndef CHROMILLA_OS9_OT_CLIENT_H_
#define CHROMILLA_OS9_OT_CLIENT_H_

#include <Multiverse.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Os9OtClient {
    UInt32 os_a[2];
    UInt32 *word8;
    UInt32 *word12;
    UInt32 *word16;
    UInt32 os_b[3];
    UInt8 flag;
    UInt8 pad[7];
} Os9OtClient;

/* Acquire the process-wide Open Transport client record (refcounted).
 * Returns pointer to the held Os9OtClient, or NULL if OT/TCP is unavailable. */
Os9OtClient *os9_ot_client_acquire(void);

/* Release one reference. Calls CloseOpenTransportPriv once the last user releases
 * (after closing all of its OT providers). */
void os9_ot_client_release(void);

#ifdef __cplusplus
}
#endif

#endif /* CHROMILLA_OS9_OT_CLIENT_H_ */
