/* Process-wide refcounted TN1173 Open Transport client record for Classic Mac OS 9. */
#include <os9_ot_client.h>

#include <string.h>

enum {
    kOs9OtInitApplication = 3,
    kOs9OtPresent         = 0x00000001,
    kOs9OtTcpPresent      = 0x00000010
};

extern pascal OSStatus InitOpenTransportPriv(UInt32 flags, Os9OtClient *client);
extern pascal void CloseOpenTransportPriv(Os9OtClient *client);
extern pascal OSErr HoldMemory(void *address, unsigned long count);
extern pascal OSErr UnholdMemory(void *address, unsigned long count);

typedef struct SharedOtState {
    Os9OtClient client;
    UInt32 client_words[3];
    int refcount;
    int held;
    int inited;
} SharedOtState;

static SharedOtState g_ot;

Os9OtClient *os9_ot_client_acquire(void)
{
    if (g_ot.inited) {
        g_ot.refcount++;
        return &g_ot.client;
    }

    long ot_resp = 0;
    if (Gestalt('otan', &ot_resp) != noErr ||
        !(ot_resp & kOs9OtPresent) ||
        !(ot_resp & kOs9OtTcpPresent)) {
        return NULL;
    }

    memset(&g_ot, 0, sizeof(g_ot));
    g_ot.client.word8  = &g_ot.client_words[0];
    g_ot.client.word12 = &g_ot.client_words[1];
    g_ot.client.word16 = &g_ot.client_words[2];
    g_ot.client.flag   = 1;

    if (HoldMemory(&g_ot, sizeof(g_ot)) == noErr)
        g_ot.held = 1;

    if (InitOpenTransportPriv(kOs9OtInitApplication, &g_ot.client) != noErr) {
        if (g_ot.held) {
            UnholdMemory(&g_ot, sizeof(g_ot));
            g_ot.held = 0;
        }
        return NULL;
    }

    g_ot.inited = 1;
    g_ot.refcount = 1;
    return &g_ot.client;
}

void os9_ot_client_release(void)
{
    if (!g_ot.inited || g_ot.refcount <= 0)
        return;
    g_ot.refcount--;
    if (g_ot.refcount == 0) {
        CloseOpenTransportPriv(&g_ot.client);
        g_ot.inited = 0;
        if (g_ot.held) {
            UnholdMemory(&g_ot, sizeof(g_ot));
            g_ot.held = 0;
        }
    }
}
