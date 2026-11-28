// nfp:user - amiibo. By default it behaves like a console with NFC available but no amiibo ever touched: the game's own
// "no amiibo" path runs (issue #282: a null IUser used to crash Dampe's amiibo option).
// Command ids follow the public IUser interface layout.
//
// Diablo III: a virtual amiibo (GitHub #22, the tester 2026-11-28). The amiibo Portal item opens a rainbow portal that waits
// for a scan (the game starts detection); on the Switch the Loot Goblin amiibo turns it into the portal to The Vault
// and any other amiibo summons a Champion pack (once a day each, the game's own limit). The server's check
// (main+0x2cc7b0 -> main+0x2c9bb0 with 1 = AmiiboPortal_TreasureGoblin, else AmiiboPortal_Default) compares the first
// two bytes of the scanned figure's id with 0x38 0xC0 - the Loot Goblin's character. So when detection starts, a tag
// "touches" at once: GetModelInfo answers with the chosen figure (PC Settings > Mods > amiibo Portal: Loot Goblin,
// another amiibo, or off). LARECOMP_AMIIBO=<16 hex digits> (the amiibo id: character, variant, type, model, series)
// overrides it; LARECOMP_AMIIBO=0 is off.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../game_addresses.h"
#include "../hle.h"
#include "../ipc.h"
#include "../settings.h"

enum { NFP_STATE_NONE = 0, NFP_STATE_INITIALIZED = 1 };
enum { DEV_INITIALIZED = 0, DEV_SEARCHING = 1, DEV_TAG_FOUND = 2, DEV_TAG_REMOVED = 3, DEV_MOUNTED = 4 };

// Result (module 115): no tag in range.
#define NFP_RESULT(desc) (0x73u | ((uint32_t)(desc) << 9))
#define RESULT_DEVICE_NOT_FOUND NFP_RESULT(64)

typedef struct {
    int state, dev_state;
    uint32_t activate_ev, deactivate_ev;  // (the game's handles from Attach*Event)
    uint8_t id[8];                        // the figure on the reader (amiibo id), when dev_state >= TAG_FOUND
} NfpUser;

static NfpUser g_nfp;  // one IUser at a time is all a game opens

static uint32_t new_event_handle(void) { return kernel_new_readable_event(); }

static void signal_handle(uint32_t h) {
    if (!h) return;
    pthread_mutex_lock(&g_klock);
    KObject *o = handle_get(h);
    if (o && o->type == KOBJ_EVENT) kernel_signal(o);
    pthread_mutex_unlock(&g_klock);
}

// The figure to scan now, as its 8-byte amiibo id; false: none (no virtual amiibo)
static bool virtual_amiibo(uint8_t id[8]) {
    const char *e = getenv("LARECOMP_AMIIBO");
    unsigned long long v = 0;
    if (e && *e) v = strtoull(e, NULL, 16);
    else if (game_is_d3()) {
        switch (g_settings.d3_amiibo) {
        case 1: v = 0x38c0000003ab0e02ull; break;  // Loot Goblin (character 0x38c0: The Vault)
        case 2: v = 0x0000000000000002ull; break;  // another amiibo (Mario, Super Smash Bros.): a Champion pack
        default: v = 0;
        }
    }
    if (!v) return false;
    for (int i = 0; i < 8; i++) id[i] = (uint8_t)(v >> (56 - 8 * i));
    return true;
}

static void *buf_zero(IpcReq *req, size_t need) {
    IpcBuf *b = out_buf(req, 0);
    if (!b || !b->addr || b->size < need) return NULL;
    memset((void *)(uintptr_t)b->addr, 0, b->size);
    return (void *)(uintptr_t)b->addr;
}

static void nfp_iuser(Service *s, IpcReq *req, IpcResp *resp) {
    (void)s;
    NfpUser *u = &g_nfp;
    bool tag = u->dev_state >= DEV_TAG_FOUND && u->dev_state != DEV_TAG_REMOVED;
    switch (req->cmd) {
    case 0:  // Initialize
        u->state = NFP_STATE_INITIALIZED;
        u->dev_state = DEV_INITIALIZED;
        break;
    case 1:  // Finalize
        u->state = NFP_STATE_NONE;
        u->dev_state = DEV_INITIALIZED;
        break;
    case 2: {  // ListDevices -> one NFC reader (the controller), so the game can search and time out / cancel
        IpcBuf *b = out_buf(req, 0);
        int n = 0;
        if (b && b->addr && b->size >= 8) {
            memset((void *)(uintptr_t)b->addr, 0, 8);  // device handle 0 (player 1 controller)
            n = 1;
        }
        OUT(uint32_t, 0) = (uint32_t)n;
        resp_size(resp, 4);
        break;
    }
    case 3:  // StartDetection: a virtual amiibo touches the reader at once
        u->dev_state = DEV_SEARCHING;
        if (virtual_amiibo(u->id)) {
            u->dev_state = DEV_TAG_FOUND;
            LOG("[nfp] virtual amiibo %02x%02x%02x%02x%02x%02x%02x%02x on the reader\n", u->id[0], u->id[1], u->id[2],
                u->id[3], u->id[4], u->id[5], u->id[6], u->id[7]);
            signal_handle(u->activate_ev);
        }
        break;
    case 4:  // StopDetection
        if (tag) signal_handle(u->deactivate_ev);
        u->dev_state = DEV_INITIALIZED;
        break;
    case 5:  // Mount
        if (tag) u->dev_state = DEV_MOUNTED;
        else resp->result = RESULT_DEVICE_NOT_FOUND;
        break;
    case 6:  // Unmount
        if (tag) u->dev_state = DEV_TAG_FOUND;
        else resp->result = RESULT_DEVICE_NOT_FOUND;
        break;
    case 13: {  // GetTagInfo: uuid[10], uuid length, reserved, protocol, tag type
        uint8_t *p = tag ? buf_zero(req, 0x58) : NULL;
        if (!p) { resp->result = RESULT_DEVICE_NOT_FOUND; break; }
        static const uint8_t uuid[7] = {0x04, 0xd3, 0x3a, 0x6c, 0x92, 0x15, 0x80};
        memcpy(p, uuid, 7);
        p[10] = 7;
        uint32_t protocol = 1, type = 2;  // ISO 14443 type A, NTAG (type 2)
        memcpy(p + 0x20, &protocol, 4);
        memcpy(p + 0x24, &type, 4);
        break;
    }
    case 14: {  // GetRegisterInfo (owner Mii, nickname): left blank
        if (!tag || !buf_zero(req, 0x100)) resp->result = RESULT_DEVICE_NOT_FOUND;
        break;
    }
    case 15: {  // GetCommonInfo: last write date, write counter, version, application area size
        uint8_t *p = tag ? buf_zero(req, 0x40) : NULL;
        if (!p) { resp->result = RESULT_DEVICE_NOT_FOUND; break; }
        uint16_t year = 2019;
        uint32_t area = 0xD8;
        memcpy(p, &year, 2);
        p[2] = 1, p[3] = 1;
        memcpy(p + 8, &area, 4);
        break;
    }
    case 16: {  // GetModelInfo: the figure's id bytes as on the tag (character, variant, type, model, series)
        uint8_t *p = tag ? buf_zero(req, 0x40) : NULL;
        if (!p) { resp->result = RESULT_DEVICE_NOT_FOUND; break; }
        memcpy(p, u->id, 7);
        break;
    }
    case 7: case 8: case 9: case 10: case 11: case 12: case 24:  // the application area: never created on this tag
        resp->result = RESULT_DEVICE_NOT_FOUND;
        break;
    case 17:  // AttachActivateEvent (signalled when a virtual amiibo touches)
        u->activate_ev = new_event_handle();
        resp->copy_handles[resp->ncopy++] = u->activate_ev;
        break;
    case 18:  // AttachDeactivateEvent
        u->deactivate_ev = new_event_handle();
        resp->copy_handles[resp->ncopy++] = u->deactivate_ev;
        break;
    case 23:  // AttachAvailabilityChangeEvent (never signalled)
        resp->copy_handles[resp->ncopy++] = new_event_handle();
        break;
    case 19:  // GetState
        OUT(uint32_t, 0) = (uint32_t)u->state;
        resp_size(resp, 4);
        break;
    case 20:  // GetDeviceState
        OUT(uint32_t, 0) = (uint32_t)u->dev_state;
        resp_size(resp, 4);
        break;
    case 21:  // GetNpadId
        OUT(uint32_t, 0) = 0;  // player 1
        resp_size(resp, 4);
        break;
    case 22:  // GetApplicationAreaSize
        OUT(uint32_t, 0) = 0xD8;
        resp_size(resp, 4);
        break;
    default:
        LOG("[nfp] IUser cmd %u (ok)\n", req->cmd);
        resp_size(resp, 0x10);
    }
    if (req->cmd != 19 && req->cmd != 20) LOG("[nfp] IUser cmd %u -> %x\n", req->cmd, resp->result);
}

SERVICE("nfp:user", nfp_user) {
    (void)s;
    if (req->cmd == 0) {  // CreateUserInterface
        ipc_return_object(resp, service_new("nfp:IUser", nfp_iuser, NULL));
        return;
    }
    LOG("[nfp] IUserManager cmd %u (ok)\n", req->cmd);
}
