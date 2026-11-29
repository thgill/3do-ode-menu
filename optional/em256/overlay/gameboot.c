/* Test27: a small foreground host owns the menu, then the selected game task.
 * Compile with GAMEBOOT_HOST for GameHost; otherwise this supplies menu IPC.
 * The shell starts this host as the normal LaunchMe application, after
 * startup scripts have released their VRAM buffers. It waits for this host
 * rather than restarting the menu. The interactive menu lives in $boot/Menu.
 * No task reownership, save write or flash command. The guarded fallback
 * invalidates one volatile CD information-valid byte; native code refills it.
 */
#include "common.h"
#include "task.h"

#define GB_PORT "EM256GameHost27"
#define GB_MAGIC 0x454d3237u
#define GB_PROTOCOL_ERROR (-0x2601)
#define GB_PROFILE_ERROR (-0x2602)
#define GB_TIMEOUT_ERROR (-0x2603)
#define GB_SCRIPT_ERROR (-0x2704)
#define GB_FILE_NOT_FOUND MakeFErr(ER_SEVER, ER_C_NSTND, ER_Fs_NoFile)
#define GB_SCRIPT_LIMIT 8192
#define GB_COMMAND_LIMIT 256

typedef struct GameBootMessage {
    uint32 magic;
    uint8 label[2048];
} GameBootMessage;

static uint32 gb_be32(const uint8 *p)
{
    return ((uint32)p[0] << 24) | ((uint32)p[1] << 16) |
           ((uint32)p[2] << 8) | (uint32)p[3];
}

/* Standard read-only Opera label, with bounded name and root extents.
 * This candidate explicitly requires a terminated volume name (1..31 bytes).
 * Values come from the selected disc; nothing here identifies a game title.
 * The full label is checked again after native CD cache refresh.
 */
static int32 gb_label_ok(const uint8 *p)
{
    int32 i, name_len;
    uint32 blocks, roots, avatars, where;

    if (!p || p[0] != 1 || p[6] != 1)
        return 0;
    for (i = 1; i <= 5; i++)
        if (p[i] != 0x5a)
            return 0;
    name_len = 0;
    for (i = 0; i < 32 && p[40+i]; i++) {
        if (p[40+i] < 32 || p[40+i] > 126 ||
            strchr("/:{}|$^", p[40+i]))
            return 0;
        name_len++;
    }
    if (!name_len || name_len == 32 ||
        !strcmp((const char *)p+40, "EM256BOOT"))
        return 0;
    blocks = gb_be32(p+80);
    roots = gb_be32(p+88);
    avatars = gb_be32(p+96);
    if (gb_be32(p+76) != 2048 || gb_be32(p+92) != 2048 ||
        !blocks || blocks > 0x001fffffu || !roots || roots > blocks || avatars > 7)
        return 0;
    for (i = 0; i <= (int32)avatars; i++) {
        where = gb_be32(p+100+4*i);
        if (!where || where > blocks-roots)
            return 0;
    }
    return 1;
}

#ifndef GAMEBOOT_HOST

int32 em_gameboot_handoff(const void *label)
{
    GameBootMessage payload;
    MsgPort *host;
    Message *reply;
    Item host_port, reply_port, msg, got;
    int32 result, i;

    if (!gb_label_ok((const uint8 *)label))
        return GB_PROFILE_ERROR;
    host_port = FindMsgPort(GB_PORT);
    if (host_port < 0)
        return host_port;
    host = (MsgPort *)LookupItem(host_port);
    if (!host || host->mp.n_Owner != KernelBase->kb_CurrentTask->t.n_Owner)
        return GB_PROTOCOL_ERROR;
    reply_port = CreateMsgPort(0, 0, 0);
    if (reply_port < 0)
        return reply_port;
    msg = CreateBufferedMsg(0, 0, reply_port, sizeof(payload));
    if (msg < 0) {
        DeleteItem(reply_port);
        return msg;
    }
    payload.magic = GB_MAGIC;
    memcpy(payload.label, label, sizeof(payload.label));
    result = SendMsg(host_port, msg, &payload, sizeof(payload));
    if (result < 0) {
        DeleteItem(msg);
        DeleteItem(reply_port);
        return result;
    }
    for (i = 0; i < 200; i++) {
        got = GetMsg(reply_port);
        if (got == msg) {
            reply = (Message *)LookupItem(msg);
            result = reply ? (int32)reply->msg_Result : GB_PROTOCOL_ERROR;
            DeleteItem(msg);
            DeleteItem(reply_port);
            return result;
        }
        if (got < 0)
            return got;
        ode_wait_usec(50000);
    }
    /* The root caller must hold on any error. Keep the live message and
     * reply port: the host might still be handling this buffered request.
     * It cannot mount/launch until this menu exits, which it will not do.
     */
    return GB_TIMEOUT_ERROR;
}

#else

#include "directory.h"
#include "directoryfunctions.h"
#include "filesystem.h"
#include "cdrom.h"
#include "debug.h"
#include "strings.h"

/* Emulator/native observers may inspect this record without changing code. */
volatile uint32 gamehost27_state[20] = { GB_MAGIC, 0, 0, 0, 0, 0, 0, 0 };
static GameBootMessage gb_request;
static ScreenContext gb_screen;
static int32 gb_display;
static DeviceStatus gb_cd_status;
static uint32 gb_label_words[512];

static char gb_volume[34];
static char gb_resolved[128];
static char gb_startup_path[48];
static char gb_command[GB_COMMAND_LIMIT];
static char gb_last_command[48];

static void gb_text(GrafCon *gc, int32 y, const char *s)
{
    MoveTo(gc, 32, y);
    DrawText8(gc, gb_screen.sc_BitmapItems[0], (const uint8 *)s);
}

static void gb_show(uint32 stage, const char *title, int32 result)
{
    GrafCon gc;
    char text[40];

    gamehost27_state[1] = stage;
    gamehost27_state[2] = (uint32)result;
    if (!gb_display) {
        if (OpenGraphicsFolio() < 0)
            return;
        memset(&gb_screen, 0, sizeof(gb_screen));
        if (CreateBasicDisplay(&gb_screen, DI_TYPE_DEFAULT, 1) < 0)
            return;
        gb_display = 1;
    }
    memset(gb_screen.sc_Bitmaps[0]->bm_Buffer, 0, gb_screen.sc_NumBitmapBytes);
    /* Normal progress stays black; error stages retain their diagnostics. */
    if (stage < 0xe0) {
        DisplayScreen(gb_screen.sc_ScreenItems[0], 0);
        return;
    }
    memset(&gc, 0, sizeof(gc));
    SetFGPen(&gc, 0x7fff);
    SetBGPen(&gc, 0);
    gb_text(&gc, 36, "EM256 TEST28 GAMEHOST");
    gb_text(&gc, 66, title);
    sprintf(text, "STAGE %02lX  RC %08lX", (unsigned long)stage,
            (unsigned long)(uint32)result);
    gb_text(&gc, 96, text);
    sprintf(text, "%.32s", gb_last_command[0] ? gb_last_command : "RETAINED KERNEL");
    gb_text(&gc, 126, text);
    sprintf(text, "CD %08lX -> %08lX", (unsigned long)gamehost27_state[8],
            (unsigned long)gamehost27_state[9]);
    gb_text(&gc, 150, text);
    sprintf(text, "CLEAR %lu LABEL %08lX", (unsigned long)gamehost27_state[18],
            (unsigned long)gamehost27_state[16]);
    gb_text(&gc, 168, text);
    sprintf(text, "KERNEL %lu IO %02lX ACT %08lX", (unsigned long)gamehost27_state[15],
            (unsigned long)gamehost27_state[12], (unsigned long)gamehost27_state[14]);
    gb_text(&gc, 186, text);
    DisplayScreen(gb_screen.sc_ScreenItems[0], 0);
}

static void gb_stop(uint32 stage, const char *title, int32 result)
{
    gb_show(stage, title, result);
    for (;;)
        WaitSignal(0);
}

/* Keep requests and their buffers live on a bounded polling failure. The
 * graphics VBL timer is independent of CD completion; no abort/free race.
 * StartIO copies IOInfo. The caller remains on the stack in gb_stop forever.
 */
static int32 gb_disc_io(Item request, IOReq *req, Item timer, IOInfo *io)
{
    int32 r, done, i, waited;

    gamehost27_state[12] = io->ioi_Command;
    r = SendIO(request, io);
    done = CheckIO(request);
    for (i = 0; r >= 0 && done == 0 && i < 600; i++) {
        waited = WaitVBL(timer, 1);
        if (waited < 0)
            gb_stop(0xed, "DISC TIMER FAILED", waited);
        done = CheckIO(request);
    }
    gamehost27_state[13] = (uint32)req->io_Error;
    gamehost27_state[14] = (uint32)req->io_Actual;
    if (done <= 0)
        gb_stop(0xed, "DISC IO STILL PENDING", r < 0 ? r : GB_TIMEOUT_ERROR);
    waited = WaitIO(request);
    if (r >= 0 && waited < 0)
        r = waited;
    if (r >= 0 && req->io_Error < 0)
        r = req->io_Error;
    return r;
}

static int32 gb_status(Item request, IOReq *req, Item timer)
{
    IOInfo io;
    int32 r;

    memset(&gb_cd_status, 0xff, sizeof(gb_cd_status));
    memset(&io, 0, sizeof(io));
    io.ioi_Command = CMD_STATUS;
    io.ioi_Recv.iob_Buffer = &gb_cd_status;
    io.ioi_Recv.iob_Len = sizeof(gb_cd_status);
    r = gb_disc_io(request, req, timer, &io);
    if (r >= 0 && (req->io_Actual != sizeof(gb_cd_status) ||
        gb_cd_status.ds_DriverIdentity != DI_MEI_CDROM ||
        gb_cd_status.ds_DriverStatusVersion != 0 ||
        gb_cd_status.ds_FamilyCode != DS_DEVTYPE_CDROM ||
        gb_cd_status.ds_MaximumStatusSize != sizeof(gb_cd_status) ||
        gb_cd_status.ds_DeviceBlockSize != 2048 ||
        gb_cd_status.ds_DeviceBlockCount < 151 ||
        !(gb_cd_status.ds_DeviceUsageFlags & DS_USAGE_FILESYSTEM) ||
        !(gb_cd_status.ds_DeviceUsageFlags & DS_USAGE_READONLY) ||
        (gb_cd_status.ds_DeviceUsageFlags & DS_USAGE_OFFLINE)))
        r = GB_PROFILE_ERROR;
    return r;
}

/* RAMP unit0 is the same read-only memory transport used by Test25's guard.
 * Use the established completion contract; poison and compare exact bytes.
 * Read each span into a bounded buffer and retain every original guard.
 */
static int32 gb_kernel_read(Item dev, uint32 address, void *data, int32 bytes)
{
    Item request;
    IOInfo io;
    IOReq *req;
    int32 r, unit;

    request = CreateIOReq(0, 0, dev, 0);
    if (request < 0)
        return request;
    memset(data, 0xa5, bytes);
    memset(&io, 0, sizeof(io));
    unit = 0;
    io.ioi_Command = CMD_READ;
    io.ioi_Offset = address;
    io.ioi_User = (uint32)&unit;
    io.ioi_Recv.iob_Buffer = data;
    io.ioi_Recv.iob_Len = bytes;
    r = DoIO(request, &io);
    req = (IOReq *)LookupItem(request);
    if (!req)
        r = GB_PROTOCOL_ERROR;
    else if (r >= 0 && req->io_Error < 0)
        r = req->io_Error;
    DeleteItem(request);
    return r;
}

static int32 gb_kernel_flags_ok(uint8 required_flags)
{
    static const uint8 head[16] = {
        0xe1,0xa0,0,0,0xe1,0xa0,0,0,0xeb,0,0,0x0c,0xeb,0,0,0x3c
    };
    static const uint8 gate[52] = {
        0xe5,0x2d,0xc0,0x04,0xe5,0x94,0xc0,0x3c,
        0xe3,0x5c,0,0,0x0a,0,0,0x05,0xe5,0xdc,0xc0,0x36,
        0xe3,0x5c,0,0,0xe4,0x9d,0xc0,0x04,0x0a,0xff,0xd3,0x03,
        0xe3,0x52,0,0x08,0xea,0xff,0xd2,0xdb,0xe4,0x9d,0xc0,0x04,
        0xe3,0x52,0,0x08,0xea,0xff,0xd2,0xd8
    };
    Item dev;
    uint8 b[52];
    int32 good;

    dev = FindAndOpenDevice("ramp");
    if (dev < 0)
        return 0;
    good = gb_kernel_read(dev, 0x28, b, 4) >= 0 && gb_be32(b) == 0x11400 &&
        gb_kernel_read(dev, 0x11400, b, 16) >= 0 && !memcmp(b, head, 16) &&
        gb_kernel_read(dev, 0x11494, b, 2) >= 0 && b[0] == 0x18 && b[1] == 0xe1 &&
        gb_kernel_read(dev, 0x114a4, b, 1) >= 0 && b[0] == required_flags &&
        gb_kernel_read(dev, 0x2a698, b, 4) >= 0 && gb_be32(b) == 0xea002d19 &&
        gb_kernel_read(dev, 0x35b04, b, 52) >= 0 && !memcmp(b, gate, 52);
    CloseItem(dev);
    gamehost27_state[15] = good;
    return good;
}

static int32 gb_kernel_ok(void)
{
    return gb_kernel_flags_ok(2);
}

/* Re-arm ordinary disc-change reset only after mounting and startup setup.
 * Helpers may have changed the native DATADISCOK/NORESETOK policy. Preserve
 * those bits; validate the entire known kernel and observed flags twice.
 * Doing this before LoadProgram also lets the game's own header update its
 * policy normally. No code, device state or save storage is changed here.
 */
static int32 gb_rearm_reset(void)
{
    Item ramp, request;
    IOInfo io;
    IOReq *req;
    uint8 flags, wanted;
    int32 r, unit;

    ramp = FindAndOpenDevice("ramp");
    if (ramp < 0) return ramp;
    request = CreateIOReq(0, 0, ramp, 0);
    if (request < 0) { CloseItem(ramp); return request; }
    flags = 0xff;
    r = GB_PROFILE_ERROR;
    if (gb_kernel_read(ramp, 0x114a4, &flags, 1) < 0 ||
        (flags & ~0x30u) != 2 || !gb_kernel_flags_ok(flags))
        goto done;
    wanted = flags | 8;
    memset(&io, 0, sizeof(io));
    unit = 0;
    io.ioi_Command = CMD_WRITE;
    io.ioi_Offset = 0x114a4;
    io.ioi_User = (uint32)&unit;
    io.ioi_Send.iob_Buffer = &wanted;
    io.ioi_Send.iob_Len = 1;
    /* Repeat immediately before mutation; readback is authoritative even
     * when transport reports a late error after applying this single byte. */
    if (!gb_kernel_flags_ok(flags)) goto done;
    r = DoIO(request, &io);
    req = (IOReq *)LookupItem(request);
    if (!req) r = GB_PROTOCOL_ERROR;
    else if (r >= 0 && req->io_Error < 0) r = req->io_Error;
    if (gb_kernel_flags_ok(wanted)) r = 0;
    else if (r >= 0) r = GB_PROFILE_ERROR;
 done:
    DeleteItem(request);
    CloseItem(ramp);
    return r;
}

/* Dynamic object discovery uses the pinned public cd-rom item and its own
 * IOReq. All addresses and exact legacy layouts are checked before inspection.
 * This only reads through the already loaded RAMP transport.
 */
static int32 gb_ram_span(uint32 address, uint32 bytes)
{
    return !(address & 3) && address >= 0x10000 &&
           bytes <= 0x200000 && address <= 0x200000-bytes;
}

static int32 gb_cd_idle(const uint8 *d, uint32 address, Item item)
{
    return d[8] == 1 && d[9] == 15 && gb_be32(d+12) == 0x474 &&
        d[20] == 0x18 && d[21] == 0xe1 && gb_be32(d+24) == (uint32)item &&
        d[0x60] == 0 && gb_be32(d+0x88) == address+0x8c &&
        gb_be32(d+0x8c) == 0 && gb_be32(d+0x90) == address+0x88 &&
        gb_be32(d+0x94) == 0 && gb_be32(d+0xb4) == gb_cd_status.ds_DeviceBlockCount &&
        d[0xfd] == 0 && d[0xfe] == 0 && d[0xff] == 8 &&
        d[0x100] == 0 && d[0x101] == 0 && d[0x103] == 1 &&
        d[0x104] == 0 && d[0x105] == 1 && d[0x106] == 0 && d[0x107] == 0 &&
        d[0x108] == 0 && (d[0x109] & 0xf1) == 0xe1 &&
        d[0x10c] == 0 && d[0x10d] == 0 && gb_be32(d+0x118) == 2048;
}

static int32 gb_invalidate_cd(Item cdrom, IOReq *cdreq)
{
    static const uint8 dispatch[32] = {
        0xe1,0xa0,0xc0,0x0d,0xe9,0x2d,0xd8,0x10,0xe2,0x4c,0xb0,0x04,
        0xe1,0x5d,0,0x0a,0xbb,0xff,0xdb,0x80,0xe1,0xa0,0x40,0,
        0xe5,0xd0,0x10,0x34,0xe2,0x41,0x10,0x01
    };
    static const uint8 status_branch[20] = {
        0xe5,0x94,0x10,0x2c,0xe5,0xd1,0x11,0x03,0xe3,0x31,0,0,
        0x09,0x1b,0x68,0x10,0x0a,0,0x06,0x0c
    };
    static const uint8 finish[28] = {
        0xe5,0xd4,0x01,0x03,0xe3,0x30,0,0,0x05,0xc4,0x50,0xff,
        0x09,0x1b,0xab,0xf0,0xe3,0xa0,0,0x08,0xe5,0xc4,0,0xff,
        0xe3,0xa0,0,0x01
    };
    uint8 d[0x11c], driver[0x44], check[32], zero, back;
    uint32 address, driver_address, name;
    Item ramp, request;
    IOInfo io;
    IOReq *req;
    int32 r, unit;

    address = (uint32)LookupItem(cdrom);
    gamehost27_state[17] = address;
    if (!gb_ram_span(address, 0x474) || (uint32)cdreq->io_Dev != address ||
        !gb_kernel_ok())
        return GB_PROFILE_ERROR;
    ramp = FindAndOpenDevice("ramp");
    if (ramp < 0)
        return ramp;
    r = GB_PROFILE_ERROR;
    if (gb_kernel_read(ramp, address, d, sizeof(d)) < 0 ||
        !gb_cd_idle(d, address, cdrom))
        goto done;
    driver_address = gb_be32(d+0x24);
    if (!gb_ram_span(driver_address, sizeof(driver)) ||
        gb_kernel_read(ramp, driver_address, driver, sizeof(driver)) < 0 ||
        driver[8] != 1 || driver[9] != 13 || gb_be32(driver+12) != sizeof(driver) ||
        driver[20] != 0x18 || driver[21] != 0xe1 || driver[0x3c] != 9 ||
        gb_be32(driver+0x30) != 0x31330)
        goto done;
    name = gb_be32(driver+16);
    if (name < 0x10000 || name > 0x200000-11 ||
        gb_kernel_read(ramp, name, check, 11) < 0 || memcmp(check, "MKE CD-ROM", 11) ||
        gb_kernel_read(ramp, 0x31330, check, sizeof(dispatch)) < 0 ||
        memcmp(check, dispatch, sizeof(dispatch)) ||
        gb_kernel_read(ramp, 0x313bc, check, sizeof(status_branch)) < 0 ||
        memcmp(check, status_branch, sizeof(status_branch)) ||
        gb_kernel_read(ramp, 0x32230, check, sizeof(finish)) < 0 ||
        memcmp(check, finish, sizeof(finish)))
        goto done;
    /* Repeat live identity/idle checks immediately before the single write.
     * Separate RAMP calls are not atomic against the CD heartbeat. Clearing
     * only the valid bit is monotonic invalidation: a race can cause another
     * native scan, never publish a guessed capacity or alter an active queue.
     */
    if ((uint32)LookupItem(cdrom) != address || (uint32)cdreq->io_Dev != address ||
        gb_kernel_read(ramp, address, d, sizeof(d)) < 0 ||
        !gb_cd_idle(d, address, cdrom) || gb_be32(d+0x24) != driver_address)
        goto done;
    request = CreateIOReq(0, 0, ramp, 0);
    if (request < 0) {
        r = request;
        goto done;
    }
    zero = 0;
    unit = 0;
    memset(&io, 0, sizeof(io));
    io.ioi_Command = CMD_WRITE;
    io.ioi_Offset = address+0x103;
    io.ioi_User = (uint32)&unit;
    io.ioi_Send.iob_Buffer = &zero;
    io.ioi_Send.iob_Len = 1;
    gamehost27_state[18]++;
    r = DoIO(request, &io);
    req = (IOReq *)LookupItem(request);
    if (!req)
        r = GB_PROTOCOL_ERROR;
    else if (r >= 0 && req->io_Error < 0)
        r = req->io_Error;
    DeleteItem(request);
    back = 0xa5;
    if (r >= 0 && (gb_kernel_read(ramp, address+0x103, &back, 1) < 0 || back != 0))
        r = GB_PROFILE_ERROR;
 done:
    CloseItem(ramp);
    return r;
}

/* One guarded cache-valid clear replaces CLOSE_DRAWER, which can select a
 * different image in the SataTo3DO reference; installed Crown behavior is unknown. A first queued STATUS may still report the
 * old count; its native Finish_Request observes valid0 and selects Idle. The
 * second STATUS runs native DiscInfo/TOC/capacity discovery. No wire07 occurs.
 */
static int32 gb_refresh_disc(Item dev)
{
    Item request, timer;
    IOReq *req;
    IOInfo io;
    int32 r;

    request = CreateIOReq(0, 0, dev, 0);
    if (request < 0)
        return request;
    req = (IOReq *)LookupItem(request);
    timer = CreateVBLIOReq();
    r = GB_PROTOCOL_ERROR;
    if (req && timer >= 0) {
        r = gb_status(request, req, timer);
        gamehost27_state[8] = gb_cd_status.ds_DeviceBlockCount;
        /* Always invalidate: two discs may have the same capacity but a
         * different TOC. Native driver remains the source of actual size. */
        if (r >= 0) {
            gamehost27_state[10] = 1;
            gb_show(0x10, "REFRESHING DISC INFO", 0);
            r = gb_invalidate_cd(dev, req);
            if (r >= 0) {
                r = gb_status(request, req, timer);
                gamehost27_state[19] = gb_cd_status.ds_DeviceBlockCount;
            }
            if (r >= 0)
                r = gb_status(request, req, timer);
        }
        gamehost27_state[9] = gb_cd_status.ds_DeviceBlockCount;
        if (r >= 0 && !gb_kernel_ok())
            r = GB_PROFILE_ERROR;
        if (r >= 0) {
            gb_show(0x11, "RECHECKING GAME DISC", 0);
            memset(gb_label_words, 0xa5, sizeof(gb_label_words));
            memset(&io, 0, sizeof(io));
            io.ioi_Command = CMD_READ;
            io.ioi_Offset = 150;
            io.ioi_Recv.iob_Buffer = gb_label_words;
            io.ioi_Recv.iob_Len = sizeof(gb_label_words);
            r = gb_disc_io(request, req, timer, &io);
            gamehost27_state[16] = gb_be32((const uint8 *)gb_label_words+72);
            if (r >= 0 && (gb_cd_status.ds_DeviceBlockCount < gb_be32(gb_request.label+80)+150 ||
                req->io_Actual != sizeof(gb_label_words) ||
                !gb_label_ok((const uint8 *)gb_label_words) ||
                memcmp(gb_label_words, gb_request.label, sizeof(gb_label_words))))
                r = GB_PROFILE_ERROR;
            if (r >= 0 && !gb_kernel_ok())
                r = GB_PROFILE_ERROR;
            gamehost27_state[11] = r >= 0;
        }
    }
    if (timer >= 0)
        DeleteItem(timer);
    DeleteItem(request);
    return r;
}

/* Read global-root entries through the public directory API. The kernel
 * constructs these from mounted filesystem nodes, so this never scans the
 * obsolete boot disc's directory sectors. Return1 matching mounted game,
 * 0 absent, -1 conflicting name/profile, -2 directory API failure.
 */
static int32 gb_mounted(void)
{
    Directory *dir;
    DirectoryEntry ent;
    int32 i, r, result;

    dir = OpenDirectoryPath("/");
    if (!dir)
        return -2;
    result = 0;
    for (i = 0; i < 32; i++) {
        memset(&ent, 0xff, sizeof(ent));
        r = ReadDirectory(dir, &ent);
        if (r < 0)
            break;
        if (!strncmp(ent.de_FileName, gb_volume+1, sizeof(ent.de_FileName))) {
            result = ent.de_UniqueIdentifier == gb_be32(gb_request.label+72) &&
                     ent.de_BlockSize == 2048 &&
                     ent.de_BlockCount == gb_be32(gb_request.label+88) &&
                     ent.de_AvatarCount == gb_be32(gb_request.label+96)+1 &&
                     ent.de_Location == gb_be32(gb_request.label+100) ? 1 : -1;
            break;
        }
    }
    if (i == 32)
        result = -2;
    CloseDirectory(dir);
    return result;
}

static int32 gb_aliases(void)
{
    static const char *names[] = {
        "boot","app","system","folios","drivers","tasks","scripts",
        "audio","dsp","aiff","languages","tuners","programs","fonts",
        "c","s","tuner","devices"
    };
    static const char *values[] = {
        "/CD-ROM","/CD-ROM","$boot/System","$system/Folios",
        "$system/Drivers","$system/Tasks","$system/Scripts","$system/Audio",
        "$audio/dsp","$audio/aiff","$drivers/Languages","$drivers/Tuners",
        "$system/Programs","{/rom2/System/Graphics/Fonts|$system/Graphics/Fonts}",
        "$programs","$scripts","StorageTuner","$boot/System/Devices"
    };
    int32 i, r;

    for (i = 0; i < (int32)(sizeof(names)/sizeof(names[0])); i++) {
        r = CreateAlias((char *)names[i], i < 2 ? gb_volume : (char *)values[i]);
        if (r < 0)
            return r;
    }
    return 0;
}

/* Guard against the old menu or a different executable being loaded through
 * a stale or conflicting mount. Use the known legacy status contract: its
 * handler may fill FileStatus while reporting actual0; required fields must
 * nevertheless be populated and fit the selected disc. Data reads stay exact; LoadProgram performs the native
 * executable-header and signature validation.
 */
static int32 gb_check_program(void)
{
    Item file, request;
    IOReq *req;
    IOInfo io;
    FileStatus status;
    uint32 *block;
    int32 r;

    block = gb_label_words;
    file = OpenDiskFile("$app/LaunchMe");
    if (file < 0)
        return file;
    request = CreateIOReq(0, 0, file, 0);
    if (request < 0) {
        CloseDiskFile(file);
        return request;
    }
    req = (IOReq *)LookupItem(request);
    r = GB_PROFILE_ERROR;
    if (req) {
        memset(&status, 0xff, sizeof(status));
        memset(&io, 0, sizeof(io));
        io.ioi_Command = CMD_STATUS;
        io.ioi_Recv.iob_Buffer = &status;
        io.ioi_Recv.iob_Len = sizeof(status);
        r = DoIO(request, &io);
        if (r >= 0 && req->io_Error < 0)
            r = req->io_Error;
        if (r >= 0 && ((req->io_Actual != 0 && req->io_Actual != sizeof(status)) ||
            status.fs.ds_MaximumStatusSize != sizeof(status) ||
            status.fs_ByteCount < 128 ||
            (uint32)status.fs_ByteCount > 0x7ffff000u ||
            (uint32)status.fs_ByteCount > gb_be32(gb_request.label+80)*2048u ||
            status.fs.ds_DeviceBlockSize != 2048 ||
            status.fs.ds_DeviceBlockCount != ((uint32)status.fs_ByteCount+2047)/2048))
            r = GB_PROFILE_ERROR;
        if (r >= 0) {
            memset(block, 0xa5, 2048);
            memset(&io, 0, sizeof(io));
            io.ioi_Command = CMD_READ;
            io.ioi_Recv.iob_Buffer = block;
            io.ioi_Recv.iob_Len = 2048;
            r = DoIO(request, &io);
            if (r >= 0 && req->io_Error < 0)
                r = req->io_Error;
            if (r >= 0 && (req->io_Actual != 2048 ||
                gb_be32((const uint8 *)block+16) != 0xef000011u))
                r = GB_PROFILE_ERROR;
        }
    }
    DeleteItem(request);
    CloseDiskFile(file);
    return r;
}

/* A small application-script runner, not a second shell. STARTOPERA has
 * already installed core services and ends in background mode. Preserve
 * AppStartup aliases, utility programs, and foreground/background requests;
 * never run STARTOPERA again or silently discard an unknown command.
 * minmem is an intentional exception: it is a developer memory-reservation
 * test, not a title dependency. Keep the established maxmem policy so the
 * resident host does not deprive games of another shell-owned memory page.
 * Nested scripts (%) and thread launches (@) stop explicitly in this build.
 */
static int32 gb_run_command(int32 *background, int32 *first)
{
    char *p, *args, *end, saved;
    Item task, timer;
    Task *child;
    uint32 seconds;
    int32 r, run_background;

    p = gb_command;
    while (*p == ' ' || *p == '\t') p++;
    run_background = *background;
    end = strchr(p, '#');
    if (end) { *end = 0; run_background = 0; }
    end = strchr(p, '&');
    if (end) { *end = 0; run_background = 1; }
    end = p+strlen(p);
    while (end > p && (end[-1] == ' ' || end[-1] == '\t')) *--end = 0;
    if (!*p) return 0;
    strncpy(gb_last_command, p, sizeof(gb_last_command)-1);
    gb_last_command[sizeof(gb_last_command)-1] = 0;
    if (strchr(p, '@') || strchr(p, '%')) return GB_SCRIPT_ERROR;
    args = p;
    while (*args && *args != ' ' && *args != '\t') args++;
    saved = *args;
    *args = 0;
    end = args;
    if (saved) {
        end++;
        while (*end == ' ' || *end == '\t') end++;
    }
    if (*first && !strcasecmp(p, "sleep")) { *first = 0; return 0; }
    *first = 0;
    if (!strcasecmp(p, "alias")) {
        p = end;
        while (*end && *end != ' ' && *end != '\t') end++;
        if (!*p || !*end) return GB_SCRIPT_ERROR;
        *end++ = 0;
        while (*end == ' ' || *end == '\t') end++;
        return *end ? CreateAlias(p, end) : GB_SCRIPT_ERROR;
    }
    if (!strcasecmp(p, "cd") || !strcasecmp(p, "setcd"))
        return *end ? ChangeDirectory(end) : GB_SCRIPT_ERROR;
    if (!strcasecmp(p, "bg") || !strcasecmp(p, "setbg")) { *background = 1; return 0; }
    if (!strcasecmp(p, "fg") || !strcasecmp(p, "setfg")) { *background = 0; return 0; }
    if (!strcasecmp(p, "minmem") || !strcasecmp(p, "setminmem") ||
        !strcasecmp(p, "maxmem") || !strcasecmp(p, "setmaxmem")) {
        ScavengeMem();
        return 0;
    }
    if (!strcasecmp(p, "killkprintf") || !strcasecmp(p, "killprintf")) {
        kprintf("%c", 4);
        return 0;
    }
    if (!strcasecmp(p, "sleep")) {
        seconds = 0;
        if (!*end) return GB_SCRIPT_ERROR;
        while (*end >= '0' && *end <= '9') {
            seconds = seconds*10+(*end++-'0');
            if (seconds > 300) return GB_SCRIPT_ERROR;
        }
        if (*end) return GB_SCRIPT_ERROR;
        timer = CreateVBLIOReq();
        if (timer < 0) return timer;
        r = WaitVBL(timer, seconds*60);
        DeleteItem(timer);
        return r;
    }
    /* LoadProgram accepts the entire command line, including utility args.
     * Failed loads are reported; successful foreground tasks follow the
     * stock shell's owner/death wait. Background tasks keep this host alive.
     */
    *args = saved;
    task = LoadProgram(p);
    if (task < 0) return task;
    ScavengeMem();
    if (!run_background) {
        for (;;) {
            child = (Task *)LookupItem(task);
            if (!child || child->t.n_Owner != KernelBase->kb_CurrentTask->t.n_Item)
                break;
            WaitSignal(SIGF_DEADTASK);
        }
    }
    return 0;
}

static int32 gb_startup(void)
{
    Item file, request;
    IOReq *req;
    IOInfo io;
    FileStatus status;
    char *text;
    uint32 size, allocated, offset, used;
    int32 r, background, first;

    file = OpenDiskFile(gb_startup_path);
    if (file == GB_FILE_NOT_FOUND) return 0;
    if (file < 0) return file;
    request = CreateIOReq(0, 0, file, 0);
    if (request < 0) { CloseDiskFile(file); return request; }
    req = (IOReq *)LookupItem(request);
    text = 0;
    allocated = 0;
    r = GB_PROTOCOL_ERROR;
    if (!req) goto done;
    memset(&status, 0xff, sizeof(status));
    memset(&io, 0, sizeof(io));
    io.ioi_Command = CMD_STATUS;
    io.ioi_Recv.iob_Buffer = &status;
    io.ioi_Recv.iob_Len = sizeof(status);
    r = DoIO(request, &io);
    if (r >= 0 && req->io_Error < 0) r = req->io_Error;
    if (r < 0) goto done;
    size = status.fs_ByteCount;
    if ((req->io_Actual != 0 && req->io_Actual != sizeof(status)) ||
        status.fs.ds_MaximumStatusSize != sizeof(status) ||
        status.fs.ds_DeviceBlockSize != 2048 || size > GB_SCRIPT_LIMIT ||
        status.fs.ds_DeviceBlockCount != (size+2047)/2048) {
        r = GB_SCRIPT_ERROR;
        goto done;
    }
    if (!size) goto done;
    allocated = (size+2047)&~2047u;
    text = (char *)AllocMem(allocated, MEMTYPE_VRAM);
    if (!text) { r = GB_SCRIPT_ERROR; goto done; }
    memset(&io, 0, sizeof(io));
    io.ioi_Command = CMD_READ;
    io.ioi_Recv.iob_Buffer = text;
    io.ioi_Recv.iob_Len = allocated;
    r = DoIO(request, &io);
    if (r >= 0 && req->io_Error < 0) r = req->io_Error;
    if (r >= 0 && req->io_Actual != allocated) r = GB_SCRIPT_ERROR;
    if (r < 0) goto done;
    /* Close before running utilities such as dismount. The script buffer is
     * already private; utilities cannot invalidate its file handle or reads.
     */
    DeleteItem(request); request = -1;
    CloseDiskFile(file); file = -1;
    offset = 0;
    background = 1;
    first = 1;
    while (offset < size && r >= 0) {
        used = 0;
        while (offset < size && text[offset] != '\r' && text[offset] != '\n') {
            if (!text[offset] || used+1 >= sizeof(gb_command)) { r = GB_SCRIPT_ERROR; break; }
            gb_command[used++] = text[offset++];
        }
        if (r < 0) break;
        if (offset < size) offset++;
        gb_command[used] = 0;
        r = gb_run_command(&background, &first);
    }
 done:
    if (text) FreeMem(text, allocated);
    if (request >= 0) DeleteItem(request);
    if (file >= 0) CloseDiskFile(file);
    ScavengeMem();
    return r;
}

int main(void)
{
    Item port, menu, msg, cdrom, mount, game;
    MsgPort *mp;
    Message *m;
    int32 accepted, r;
    uint32 signals;

    gamehost27_state[1] = 1;
    port = CreateUniqueMsgPort(GB_PORT, 0, 0);
    if (port < 0)
        gb_stop(0xe1, "HOST PORT FAILED", port);
    mp = (MsgPort *)LookupItem(port);
    if (!mp)
        gb_stop(0xe2, "HOST PORT MISSING", GB_PROTOCOL_ERROR);
    signals = mp->mp_Signal | SIGF_DEADTASK;
    /* No aliases are changed while the menu still needs its boot files. */
    menu = LoadProgram("$boot/Menu");
    if (menu < 0)
        gb_stop(0xe3, "MENU LOAD FAILED", menu);
    /* LoadProgram frees its temporary header buffer after its own scavenger.
     * Return any now-empty host pages while the child owns its loaded image.
     */
    ScavengeMem();
    gamehost27_state[3] = (uint32)menu;
    gamehost27_state[1] = 2;
    accepted = 0;
    while (!accepted || LookupItem(menu) != 0) {
        while ((msg = GetMsg(port)) > 0) {
            m = (Message *)LookupItem(msg);
            r = GB_PROTOCOL_ERROR;
            if (!accepted && m && m->msg.n_Owner == menu &&
                m->msg_DataSize == sizeof(gb_request) && m->msg_DataPtr) {
                memcpy(&gb_request, m->msg_DataPtr, sizeof(gb_request));
                if (gb_request.magic == GB_MAGIC && gb_label_ok(gb_request.label))
                    r = 0;
                else
                    r = GB_PROFILE_ERROR;
            }
            if (ReplyMsg(msg, r, 0, 0) >= 0 && r == 0) {
                accepted = 1;
                gamehost27_state[1] = 3;
            }
        }
        if (!LookupItem(menu)) {
            if (!accepted)
                gb_stop(0xe4, "MENU EXITED EARLY", GB_PROTOCOL_ERROR);
            break;
        }
        WaitSignal(signals);
    }
    /* The entire menu task is now gone, so the kernel has freed its image,
     * heap, screens, instruments and open handles. The host keeps shell alive.
     */
    gamehost27_state[1] = 4;
    sprintf(gb_volume, "/%s", (char *)gb_request.label+40);
    sprintf(gb_startup_path, "%s/AppStartup", gb_volume);
    gb_show(4, "MOUNTING GAME", 0);
    cdrom = FindAndOpenDevice("cd-rom");
    if (cdrom < 0)
        gb_stop(0xe6, "CD DEVICE FAILED", cdrom);
    r = gb_refresh_disc(cdrom);
    if (r < 0)
        gb_stop(0xee, "DISC REFRESH FAILED", r);
    r = gb_mounted();
    if (r < 0)
        gb_stop(0xe5, "MOUNT NAME CONFLICT", r);
    if (r == 0) {
        mount = MountFileSystem(cdrom, 0, 0);
        gamehost27_state[4] = (uint32)mount;
        if (mount < 0)
            gb_stop(0xe7, "GAME MOUNT FAILED", mount);
        /* Keep the successful raw-device open for the mounted volume. */
    }
    if (gb_mounted() != 1)
        gb_stop(0xe8, "GAME ROOT MISMATCH", GB_PROFILE_ERROR);
    r = gb_aliases();
    if (r < 0)
        gb_stop(0xea, "GAME ALIAS FAILED", r);
    r = ChangeDirectory(gb_volume);
    if (r < 0)
        gb_stop(0xeb, "GAME DIRECTORY FAILED", r);
    gb_show(6, "STARTING GAME", 0);
    if (gb_display) {
        DeleteBasicDisplay(&gb_screen);
        CloseGraphicsFolio();
        gb_display = 0;
    }
    r = gb_startup();
    if (r < 0)
        gb_stop(0xef, "APPSTARTUP FAILED", r);
    /* Respect a game's app alias, but resolve it through the public API
     * and require its final directory to be on this selected volume. */
    r = ChangeDirectory("$app");
    if (r >= 0) r = GetDirectory(gb_resolved, sizeof(gb_resolved));
    if (r < 0 || strncmp(gb_resolved, gb_volume, strlen(gb_volume)) ||
        (gb_resolved[strlen(gb_volume)] && gb_resolved[strlen(gb_volume)] != '/'))
        gb_stop(0xe9, "GAME APP PATH FAILED", r < 0 ? r : GB_PROFILE_ERROR);
    r = gb_check_program();
    if (r < 0)
        gb_stop(0xe9, "GAME FILE CHECK FAILED", r);
    gb_last_command[0] = 0;
    r = gb_rearm_reset();
    if (r < 0)
        gb_stop(0xf0, "DISC RESET ARM FAILED", r);
    /* AppStartup may intentionally override $app; follow native LaunchApp.
     * LoadProgram still performs the final executable/signature checks. */
    game = LoadProgram("$app/LaunchMe");
    gamehost27_state[5] = (uint32)game;
    if (game < 0)
        gb_stop(0xec, "GAME LOAD FAILED", game);
    ScavengeMem();
    gamehost27_state[1] = 7;
    /* Remain a quiet parent for the game and any successor it hands to us.
     * Never return to shell or paint over a successor after LaunchMe exits.
     */
    for (;;) {
        WaitSignal(SIGF_DEADTASK);
        if (!LookupItem(game))
            gamehost27_state[6] = 1;
    }
}
#endif
