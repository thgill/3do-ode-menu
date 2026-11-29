/* Test27: preserve the Test25 retained-kernel measurement, then hand the
 * validated label to the preloaded GameHost and exit this resource owner.
 * The only memory write outside this task is the guarded Sherry LUNCH byte.
 * No filesystem mount, game executable, firmware update or save write occurs.
 */
#include "common.h"
#ifdef EM256_GAMEBOOT
#include "stdlib.h"
#endif

#define GP_SHERRY 0x00011400u
#define GP_FLAGS  (GP_SHERRY + 0xa4u)
#define GP_PIO    0x0002a698u
#define GP_GATE   0x00035b04u
#define GP_COOKIE 0x47503236u
#define GP_READ_TRIES 200

static const uint8 gp_sherry_head[16] = {
    0xe1,0xa0,0x00,0x00,0xe1,0xa0,0x00,0x00,
    0xeb,0x00,0x00,0x0c,0xeb,0x00,0x00,0x3c
};
static const uint8 gp_pio_word[4] = {0xea,0x00,0x2d,0x19};
static const uint8 gp_gate_bytes[52] = {
    0xe5,0x2d,0xc0,0x04,0xe5,0x94,0xc0,0x3c,
    0xe3,0x5c,0x00,0x00,0x0a,0x00,0x00,0x05,
    0xe5,0xdc,0xc0,0x36,0xe3,0x5c,0x00,0x00,
    0xe4,0x9d,0xc0,0x04,0x0a,0xff,0xd3,0x03,
    0xe3,0x52,0x00,0x08,0xea,0xff,0xd2,0xdb,
    0xe4,0x9d,0xc0,0x04,0xe3,0x52,0x00,0x08,
    0xea,0xff,0xd2,0xd8
};

typedef struct GameProbe {
    const char *stage;
    int32 holding, guard, retained, changed, raw_valid, restore;
    int32 c5_called, c5_result, read_result, read_error, read_actual;
    int32 read_wait, read_pending;
    uint32 flags, pio, before_id, after_id, before_blocks, after_blocks;
    uint32 before_root, after_root, nonce;
    Item live_dev, live_req;
    char before_name[33], after_name[33];
} GameProbe;

static GameProbe gp;
static volatile uint32 gp_cookie[4];
/* Static buffers deliberately survive a stalled asynchronous read. */
static uint32 gp_before_words[512], gp_after_words[512];

static uint32 gp_be32(const uint8 *p)
{
    return ((uint32)p[0] << 24) | ((uint32)p[1] << 16) |
           ((uint32)p[2] << 8) | (uint32)p[3];
}

static void gp_draw(void)
{
    char s[64];

    gfx_frame_begin();
    /* Quiet successful handoff; keep the same frame wait and presentation. */
    if (!gp.holding) {
        gfx_frame_clear_black();
        gfx_frame_end();
        return;
    }
    gfx_text5(32, 28, "EM256 TEST28 HANDOFF", 0, P_TEXT);
    gfx_text5(32, 46, gp.stage, 0, P_ACCENT);
    sprintf(s, "GUARD %d  RETAIN %d  NEW DISC %d",
            (int)gp.guard, (int)gp.retained, (int)gp.changed);
    gfx_text5(32, 64, s, 0, P_TEXT);
    sprintf(s, "FLAGS %02lX  PIO %08lX", (unsigned long)gp.flags,
            (unsigned long)gp.pio);
    gfx_text5(32, 78, s, 0, P_TEXT);
    sprintf(s, "COOKIE %08lX  C5 %08lX", (unsigned long)gp.nonce,
            (unsigned long)(uint32)gp.c5_result);
    gfx_text5(32, 92, s, 0, P_TEXT);
    sprintf(s, "SEND %08lX  ERR %08lX", (unsigned long)(uint32)gp.read_result,
            (unsigned long)(uint32)gp.read_error);
    gfx_text5(32, 106, s, 0, P_TEXT);
    sprintf(s, "ACT %08lX  WAIT %08lX", (unsigned long)(uint32)gp.read_actual,
            (unsigned long)(uint32)gp.read_wait);
    gfx_text5(32, 120, s, 0, P_TEXT);
    sprintf(s, "OLD %08lX  NEW %08lX", (unsigned long)gp.before_id,
            (unsigned long)gp.after_id);
    gfx_text5(32, 138, s, 0, P_TEXT);
    sprintf(s, "OLD: %.32s", gp.before_name);
    gfx_text5(32, 152, s, 0, P_TEXT);
    sprintf(s, "NEW: %.32s", gp.after_name);
    gfx_text5(32, 166, s, 0, P_TEXT);
    if (gp.holding) {
        gfx_text5(32, 190, "DIAGNOSTIC HOLD - POWER OFF", 0, P_ACCENT);
        gfx_text5(32, 204, "NO GAME PROGRAM STARTED", 0, P_DIM);
    }
    gfx_frame_end();
}

static void gp_hold(const char *stage)
{
    gp.stage = stage;
    gp.holding = 1;
    for (;;)
        gp_draw();
}

/* The exact installed Test22 kernel, retained by Test23/24, is the only
 * accepted target. Read through ramp unit0, not direct user-mode hardware.
 * A failed identity check performs no write and never launches an image.
 */
static int32 gp_identity(uint8 required_flags)
{
    uint8 p[4], head[16], ver[2], flags, gate[52];

    memset(p, 0, sizeof(p));
    if (ramp_read(0, 0x28, p, 4) < 0 || gp_be32(p) != GP_SHERRY)
        return 0;
    memset(head, 0, sizeof(head));
    if (ramp_read(0, GP_SHERRY, head, 16) < 0 ||
        memcmp(head, gp_sherry_head, 16) != 0)
        return 0;
    memset(ver, 0, sizeof(ver));
    if (ramp_read(0, GP_SHERRY + 0x94, ver, 2) < 0 ||
        ver[0] != 0x18 || ver[1] != 0xe1)
        return 0;
    flags = 0xff;
    if (ramp_read(0, GP_FLAGS, &flags, 1) < 0)
        return 0;
    gp.flags = flags;
    if (flags != required_flags)
        return 0;
    memset(p, 0, sizeof(p));
    if (ramp_read(0, GP_PIO, p, 4) < 0)
        return 0;
    gp.pio = gp_be32(p);
    if (memcmp(p, gp_pio_word, 4) != 0)
        return 0;
    memset(gate, 0, sizeof(gate));
    if (ramp_read(0, GP_GATE, gate, 52) < 0 ||
        memcmp(gate, gp_gate_bytes, 52) != 0)
        return 0;
    return 1;
}

static int32 gp_restore_flags(void)
{
    uint8 flags;

    if (!gp_identity(0x02))
        return 0;
    flags = 0x0a;
    /* Readback is authoritative even if the transport reports an error after
     * applying this one byte. An unknown identity is never written to. */
    ramp_write(0, GP_FLAGS, &flags, 1);
    if (gp_identity(0x0a)) {
        gp.restore = 1;
        return 1;
    }
    return 0;
}

/* cd-rom CMD_READ addresses absolute frames. MountFileSystem.c sets a
 * zero CD volume offset to150 and reads avatar0 at that offset; the MKE
 * driver converts this caller offset directly to MSF. Both pre and post
 * reads require a full2048-byte Opera label with blocksize2048. The first
 * read verifies this convention on the actual device before any mutation.
 */
static int32 gp_label(uint32 *words, int32 after)
{
    IOInfo io;
    IOReq *req;
    int32 i, done;
    uint8 *p;
    char *name;

    gp.raw_valid = 0;
    gp.read_result = gp.read_error = gp.read_actual = gp.read_wait = 0;
    gp.read_pending = 0;
    gp.live_dev = FindAndOpenDevice("cd-rom");
    if (gp.live_dev < 0) {
        gp.read_result = gp.live_dev;
        return 0;
    }
    gp.live_req = CreateIOReq("em256probe", 0, gp.live_dev, 0);
    if (gp.live_req < 0) {
        gp.read_result = gp.live_req;
        CloseItem(gp.live_dev);
        gp.live_dev = -1;
        return 0;
    }
    req = (IOReq *)LookupItem(gp.live_req);
    if (!req) {
        gp.read_result = -1;
        DeleteItem(gp.live_req);
        CloseItem(gp.live_dev);
        gp.live_req = gp.live_dev = -1;
        return 0;
    }
    memset(words, 0xa5, 2048);
    memset(&io, 0, sizeof(io));
    io.ioi_Command = CMD_READ;
    io.ioi_Unit = 0;
    io.ioi_Offset = 150;
    io.ioi_Recv.iob_Buffer = words;
    io.ioi_Recv.iob_Len = 2048;
    gp.stage = after ? "POST-C5: RAW LABEL READ" : "PRE-C5: RAW LABEL READ";
    gp_draw();
    gp.read_result = SendIO(gp.live_req, &io);
    done = CheckIO(gp.live_req);
    for (i = 0; gp.read_result >= 0 && done == 0 && i < GP_READ_TRIES; i++) {
        ode_wait_usec(50000);
        done = CheckIO(gp.live_req);
    }
    gp.read_error = req->io_Error;
    gp.read_actual = req->io_Actual;
    if (done <= 0) {
        /* Do not free or return while the request may own the buffer.
         * It may complete later, but this diagnostic intentionally holds.
         * No unbounded WaitIO/AbortIO is attempted on the stalled request.
         */
        gp.read_pending = 1;
        gp_hold(after ? "POST READ PENDING - HELD" : "PRE READ PENDING - HELD");
    }
    gp.read_wait = WaitIO(gp.live_req);
    gp.read_error = req->io_Error;
    gp.read_actual = req->io_Actual;
    DeleteItem(gp.live_req);
    CloseItem(gp.live_dev);
    gp.live_req = gp.live_dev = -1;
    if (gp.read_result < 0 || gp.read_wait < 0 || gp.read_error < 0 ||
        gp.read_actual != 2048)
        return 0;
    p = (uint8 *)words;
    if (p[0] != 1 || p[1] != 0x5a || p[2] != 0x5a || p[3] != 0x5a ||
        p[4] != 0x5a || p[5] != 0x5a || p[6] != 1 ||
        gp_be32(p + 76) != 2048 || gp_be32(p + 80) == 0 ||
        gp_be32(p + 92) != 2048 || gp_be32(p + 96) > 7)
        return 0;
    name = after ? gp.after_name : gp.before_name;
    for (i = 0; i < 32 && p[40+i] != 0; i++)
        name[i] = p[40+i] >= 32 && p[40+i] <= 126 ? (char)p[40+i] : '?';
    name[i] = 0;
    if (after) {
        gp.after_id = gp_be32(p+72);
        gp.after_blocks = gp_be32(p+80);
        gp.after_root = gp_be32(p+100);
    } else {
        gp.before_id = gp_be32(p+72);
        gp.before_blocks = gp_be32(p+80);
        gp.before_root = gp_be32(p+100);
    }
    gp.raw_valid = 1;
    return 1;
}

void em_game_launch_probe(void)
{
    uint8 flags;
    uint32 nonce;

    memset(&gp, 0, sizeof(gp));
    gp.live_req = gp.live_dev = -1;
    gp.stage = "PRE-C5: CHECKING KERNEL";
    gp_draw();
    if (!gp_identity(0x0a))
        gp_hold("STOP: KERNEL GUARD FAILED");
    if (!gp_label(gp_before_words, 0))
        gp_hold("STOP: PRE LABEL FAILED");
#ifdef EM256_GAMEBOOT
    if (strcmp(gp.before_name, "EM256BOOT") != 0)
        gp_hold("STOP: WRONG BOOT VOLUME");
#endif
    /* Repeat the guard after the read, immediately before the one byte write. */
    if (!gp_identity(0x0a))
        gp_hold("STOP: KERNEL CHANGED");
    gp.guard = 1;
    nonce = gfx_vbl_count() ^ GP_COOKIE;
    gp.nonce = nonce;
    gp_cookie[0] = GP_COOKIE;
    gp_cookie[1] = nonce;
    gp_cookie[2] = ~GP_COOKIE;
    gp_cookie[3] = ~nonce;
    gp.stage = "PRE-C5: RETENTION ARMED";
    gp_draw();
    flags = 0x02;
    if (ramp_write(0, GP_FLAGS, &flags, 1) < 0) {
        if (gp_identity(0x0a))
            gp_hold("FLAG WRITE FAILED: UNCHANGED");
        gp_hold(gp_restore_flags() ? "FLAG ERROR: FLAGS RESTORED" :
                                   "FLAG ERROR: STATE UNKNOWN");
    }
    if (!gp_identity(0x02))
        gp_hold(gp_restore_flags() ? "FLAG CHECK: FLAGS RESTORED" :
                                   "FLAG CHECK: STATE UNKNOWN");
    gp.c5_called = 1;
    gp.c5_result = ode_c5_launch();
    if (gp.c5_result < 0) {
        /* A C5 failure is the only post-write recovery case. Do not touch
         * another kernel or overwrite flags if identity changed meanwhile.
         */
        gp_restore_flags();
        gp_hold(gp.restore ? "C5 ERROR: FLAGS RESTORED" : "C5 ERROR: RESTORE UNCONFIRMED");
    }
    /* Preserve the stock command's quiet handoff interval. */
    ode_sleep_quiet(7);
    gp.stage = "POST-C5: EXECUTION RESUMED";
    gp_draw();
    if (gp_cookie[0] != GP_COOKIE || gp_cookie[1] != nonce ||
        gp_cookie[2] != ~GP_COOKIE || gp_cookie[3] != ~nonce)
        gp_hold("STOP: RAM COOKIE CHANGED");
    if (!gp_identity(0x02))
        gp_hold("STOP: POST KERNEL CHANGED");
    gp.retained = 1;
    if (!gp_label(gp_after_words, 1))
        gp_hold("RETAINED: POST LABEL FAILED");
    gp.changed = gp.before_id != gp.after_id ||
                 gp.before_blocks != gp.after_blocks ||
                 gp.before_root != gp.after_root ||
                 strcmp(gp.before_name, gp.after_name) != 0;
#ifdef EM256_GAMEBOOT
    if (!gp.changed)
        gp_hold("RETAINED: LABEL UNCHANGED");
    gp.stage = "RETAINED: STARTING GAME";
    gp_draw();
    gp.read_result = em_gameboot_handoff(gp_after_words);
    if (gp.read_result < 0)
        gp_hold("STOP: GAME HOST REJECTED");
    /* GameHost is our parent and already holds a private label copy. It waits
     * for this task's deletion before allocating the game's image/assets. */
    exit(0);
#endif
    gp_hold(gp.changed ? "RETAINED: NEW LABEL READ" : "RETAINED: LABEL UNCHANGED");
}
