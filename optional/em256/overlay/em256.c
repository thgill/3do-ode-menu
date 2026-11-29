/* FZ-EM256 support for an internal ODE. The supplied StorageDriver exposes
 * depot_nvram unit 0; only load it after checking the cached XBUS identity.
 * Never format. Copy creates new files only; existing destinations are kept.
 */
#include "common.h"
#ifndef HOST_BUILD
#include "strings.h"
#include "directory.h"
#include "directoryfunctions.h"
#include "filesystem.h"
#include "driver.h"
#define EM_MAX_FILES 256
#define EM_MAX_BYTES 262144
static DirectoryEntry em_entries[EM_MAX_FILES];
static char em_volume[64];
static const char *em_root[2] = {"/NVRAM", em_volume};

typedef struct {
    const char *stage;
    int32 result, error, requested, actual, offset, command, first_actual;
    int is_io, repeated;
} EmTrace;
typedef struct {
    int length, payload, type; /* -1: not compared, 0: different, 1: match */
    uint32 source_bytes, destination_bytes, source_type, destination_type;
} EmVerify;
static EmTrace em_trace;
static EmVerify em_verify;
static char em_repeat_stage[40];

static void em_stage(const char *stage)
{
    memset(&em_trace, 0, sizeof(em_trace));
    em_trace.stage = stage;
}

static int em_fail(const char *stage, int32 result)
{
    em_stage(stage);
    em_trace.result = result;
    return -1;
}

static int32 em_result_io(Item req, int32 cmd, int32 off, void *buf, int32 len, int write, const char *stage)
{
    IOInfo i;
    IOReq *r;
    FileStatus *status;
    int32 e;
    em_stage(stage);
    em_trace.is_io = 1;
    em_trace.command = cmd;
    em_trace.offset = off;
    em_trace.requested = len;
    memset(&i, 0, sizeof(i));
    i.ioi_Command = cmd;
    i.ioi_Offset = off;
    if (cmd == CMD_STATUS) memset(buf, 0xff, len);
    if (write) { i.ioi_Send.iob_Buffer = buf; i.ioi_Send.iob_Len = len; }
    else { i.ioi_Recv.iob_Buffer = buf; i.ioi_Recv.iob_Len = len; }
    e = DoIO(req, &i);
    r = (IOReq *)LookupItem(req);
    em_trace.result = e;
    em_trace.error = r ? r->io_Error : 0;
    em_trace.actual = r ? r->io_Actual : 0;
    if (!r) em_trace.stage = "IO REQUEST LOST";
    if (e < 0 || !r || r->io_Error < 0) return -1;
    if (cmd == CMD_STATUS) {
        /* This FileSystem also leaves successful file-status io_Actual at
         * zero. A reported nonzero short count is still an error. All callers
         * here request FileStatus; poison/validate its used fields so an
         * omitted tail cannot masquerade as the size of an empty save. */
        if (len != sizeof(FileStatus) || (r->io_Actual != 0 && r->io_Actual != len)) return -1;
        status = (FileStatus *)buf;
        if (status->fs.ds_MaximumStatusSize < sizeof(FileStatus) ||
            status->fs.ds_MaximumStatusSize == 0xffffffffUL ||
            status->fs.ds_DeviceBlockCount == 0xffffffffUL ||
            status->fs_ByteCount > EM_MAX_BYTES) return -1;
    }
    /* This FileSystem's LinkedMem write completion leaves io_Actual at zero,
     * including successful writes. Check its error result here; em_copy must
     * reopen, read back and compare data and metadata before claiming success.
     * Reads still require every requested byte. */
    return 0;
}

static int32 em_io(Item req, int32 cmd, int32 off, void *buf, int32 len, int write, const char *stage)
{
    if (em_result_io(req, cmd, off, buf, len, write, stage) < 0) return -1;
    if (cmd == CMD_READ && em_trace.actual != len) return -1;
    return 0;
}

/* The supplied StorageDriver also completes successful reads with actual=0.
 * This exception applies only to the mounted EM side. Distinct initial fills
 * make bytes untouched in both reads disagree. A match therefore witnesses
 * every requested byte, including block padding, while checking repeatability.
 * Nonzero short counts and errors never receive this exception. */
static int em_read_memory(Item req, int32 off, uint8 *buf, int32 len, const char *stage)
{
    uint8 *again;
    int32 result;
    memset(buf, 0xa5, len);
    if (em_result_io(req, CMD_READ, off, buf, len, 0, stage) < 0) return -1;
    if (em_trace.actual == len) return 0;
    if (em_trace.actual != 0) return -1;
    again = (uint8 *)AllocMem(len, MEMTYPE_ANY | MEMTYPE_FILL);
    if (!again) return em_fail("EM READ CHECK MEMORY", len);
    memset(again, 0x5a, len);
    sprintf(em_repeat_stage, "%s AGAIN", stage);
    result = em_result_io(req, CMD_READ, off, again, len, 0, em_repeat_stage);
    em_trace.repeated = 1;
    em_trace.first_actual = 0;
    if (result >= 0 && em_trace.actual != 0 && em_trace.actual != len) result = -1;
    if (result >= 0 && memcmp(buf, again, len)) {
        em_trace.stage = "EM READ REPEAT DIFFERS";
        result = -1;
    }
    FreeMem(again, len);
    return result;
}

/* The hardware transfer count is 16 bits. Keep each request below 64 KiB
 * and use filesystem block offsets, including for saves larger than 64 KiB. */
static int em_transfer(Item req, int cmd, uint8 *buf, int32 len, uint32 blocksize, const char *stage, int memory_unit)
{
    int32 off = 0, part, limit;
    limit = (32768 / blocksize) * blocksize;
    if (!limit) return -1;
    while (off < len) {
        part = len - off;
        if (part > limit) part = limit;
        if (cmd == CMD_READ && memory_unit) {
            if (em_read_memory(req, off / blocksize, buf + off, part, stage) < 0) return -1;
        } else if (em_io(req, cmd, off / blocksize, buf + off, part, cmd == CMD_WRITE, stage) < 0) return -1;
        off += part;
    }
    return 0;
}

/* FSSTAT gives usable free space. Raw device status supplies the actual
 * capacity; used = total - free includes filesystem and allocation overhead.
 * Neither query changes saves. Do not estimate totals from free + used blocks. */
typedef struct {
    int available;
    uint32 free_bytes, total_bytes, used_bytes;
} EmSpace;
static EmSpace em_space[2];

static uint32 em_device_total(int side)
{
    Item dev = -1, req = -1;
    IOInfo info;
    IOReq *result;
    DeviceStatus status;
    int32 error;
    uint32 total = 0;
    /* Original Operator: ram unit3 is internal NVRAM. Signed StorageDriver:
     * depot_nvram unit0 is the mounted EM256 and reports its discovered size. */
    dev = FindAndOpenDevice(side ? "depot_nvram" : "ram");
    if (dev < 0) goto done;
    req = CreateIOReq(0, 0, dev, 0);
    if (req < 0) goto done;
    memset(&info, 0, sizeof(info));
    memset(&status, 0xff, sizeof(status));
    info.ioi_Command = CMD_STATUS;
    info.ioi_Unit = side ? 0 : 3;
    info.ioi_Recv.iob_Buffer = &status;
    info.ioi_Recv.iob_Len = sizeof(status);
    error = DoIO(req, &info);
    result = (IOReq *)LookupItem(req);
    if (error < 0 || !result || result->io_Error < 0 ||
        (result->io_Actual != 0 && result->io_Actual != sizeof(status))) goto done;
    /* Identity10 is the supplied StorageDriver; RAM uses the SDK's DI_RAM. */
    if (status.ds_DriverIdentity != (side ? 10 : DI_RAM) ||
        status.ds_MaximumStatusSize < sizeof(status) || status.ds_MaximumStatusSize == 0xffffffffUL ||
        !status.ds_DeviceBlockSize || status.ds_DeviceBlockSize > 4096 ||
        !status.ds_DeviceBlockCount || status.ds_DeviceBlockCount > EM_MAX_BYTES / status.ds_DeviceBlockSize ||
        !(status.ds_DeviceUsageFlags & DS_USAGE_FILESYSTEM) ||
        (status.ds_DeviceUsageFlags & (DS_USAGE_READONLY | DS_USAGE_OFFLINE))) goto done;
    total = status.ds_DeviceBlockCount * status.ds_DeviceBlockSize;
done:
    if (req >= 0) DeleteItem(req);
    if (dev >= 0) CloseItem(dev);
    return total;
}

static void em_space_read(int side)
{
    Item file = -1, req = -1;
    IOInfo info;
    IOReq *result;
    FileSystemStat stat;
    int32 error;
    uint32 total, free_bytes;
    uint32 required = FSSTAT_BLOCKSIZE | FSSTAT_FREE;
    memset(&em_space[side], 0, sizeof(em_space[side]));
    total = em_device_total(side);
    if (!total) goto done;
    file = OpenDiskFile((char *)em_root[side]);
    if (file < 0) goto done;
    req = CreateIOReq(0, 0, file, 0);
    if (req < 0) goto done;
    memset(&info, 0, sizeof(info));
    memset(&stat, 0xff, sizeof(stat));
    info.ioi_Command = FILECMD_FSSTAT;
    info.ioi_Recv.iob_Buffer = &stat;
    info.ioi_Recv.iob_Len = sizeof(stat);
    error = DoIO(req, &info);
    result = (IOReq *)LookupItem(req);
    /* Original FSSTAT may leave actual=0. Its valid bitmap is set only after
     * the linked allocation scan finishes. Invalid fields mean unavailable. */
    if (error < 0 || !result || result->io_Error < 0 ||
        (result->io_Actual != 0 && result->io_Actual != sizeof(stat))) goto done;
    if ((stat.fst_BitMap & required) != required || (stat.fst_BitMap & ~0x3fUL) ||
        !stat.fst_BlockSize || stat.fst_BlockSize > 4096 ||
        stat.fst_Free > total / stat.fst_BlockSize) goto done;
    free_bytes = stat.fst_Free * stat.fst_BlockSize;
    em_space[side].free_bytes = free_bytes;
    em_space[side].total_bytes = total;
    em_space[side].used_bytes = total - free_bytes;
    em_space[side].available = 1;
done:
    if (req >= 0) DeleteItem(req);
    if (file >= 0) CloseDiskFile(file);
}

static void em_space_refresh(void)
{
    em_space_read(0);
    em_space_read(1);
}

static void em_space_line(int side, char *line)
{
    char total[16];
    uint32 used10, total10;
    const char *label = side ? "EM256" : "CONSOLE";
    if (!em_space[side].available) {
        sprintf(line, "%s SPACE UNAVAILABLE", label);
        return;
    }
    used10 = (em_space[side].used_bytes * 10 + 512) / 1024;
    total10 = (em_space[side].total_bytes * 10 + 512) / 1024;
    if (em_space[side].total_bytes % 1024 == 0)
        sprintf(total, "%lu", (unsigned long)(em_space[side].total_bytes / 1024));
    else sprintf(total, "%lu.%lu", (unsigned long)(total10 / 10), (unsigned long)(total10 % 10));
    sprintf(line, "%s USED %lu.%lu/%sKB", label,
            (unsigned long)(used10 / 10), (unsigned long)(used10 % 10), total);
}

/* Read cached enumeration only. No mount, vendor command, or bus reset. */
int em256_presence(void)
{
    Item dev, req;
    Device *device;
    IOInfo io;
    IOReq *request;
    uint32 status[16];
    int32 unit, max_unit, result, answer;
    dev = FindAndOpenDevice("xbus");
    if (dev < 0) return -1;
    device = (Device *)LookupItem(dev);
    if (!device || device->dev_MaxUnitNum > 7) {
        CloseItem(dev);
        return -1;
    }
    max_unit = device->dev_MaxUnitNum;
    req = CreateIOReq(0, 0, dev, 0);
    if (req < 0) { CloseItem(dev); return -1; }
    answer = 0;
    for (unit = 0; unit <= max_unit; unit++) {
        memset(&io, 0, sizeof(io));
        memset(status, 0, sizeof(status));
        io.ioi_Command = CMD_STATUS;
        io.ioi_Unit = unit;
        io.ioi_Recv.iob_Buffer = status;
        io.ioi_Recv.iob_Len = sizeof(status);
        result = DoIO(req, &io);
        request = (IOReq *)LookupItem(req);
        if (result < 0 || !request || request->io_Error < 0 || request->io_Actual < 44) {
            answer = -1;
            break;
        }
        if (status[9] == 0x20 && status[10] == 0x600) {
            answer = 1;
            break;
        }
        /* Only the known CD device plus no other enumerated units is a
         * confirmed absence. Unknown peripherals retain the RC2 path. */
        if (unit != 0 || status[9] != 0x10 || status[10] != 1)
            answer = -1;
    }
    DeleteItem(req);
    CloseItem(dev);
    return answer;
}

static int em_mount(void)
{
    Item dev, req, task;
    IOInfo i;
    IOReq *r;
    uint32 status[16];
    int32 err, n;
    Directory *d;
    FileSystem *fs;
    /* CMD_STATUS returns cached identity, not a vendor command to the device.
     * The original driver is fixed to XBUS 1, manufacturer 0x20 / device 0x600. */
    dev = FindAndOpenDevice("xbus");
    if (dev < 0) return -1;
    req = CreateIOReq(0, 0, dev, 0);
    if (req < 0) { CloseItem(dev); return -1; }
    memset(&i, 0, sizeof(i)); memset(status, 0, sizeof(status));
    i.ioi_Command = CMD_STATUS; i.ioi_Unit = 1;
    i.ioi_Recv.iob_Buffer = status; i.ioi_Recv.iob_Len = sizeof(status);
    err = DoIO(req, &i); r = (IOReq *)LookupItem(req);
    if (err >= 0 && r && r->io_Error >= 0 && r->io_Actual >= 44 &&
        status[9] == 0x20 && status[10] == 0x600) err = 0;
    else err = -1;
    DeleteItem(req); CloseItem(dev);
    if (err < 0) return -1;
    dev = FindAndOpenDevice("depot_nvram");
    if (dev < 0) {
        task = LoadProgram("$boot/System/Drivers/StorageDriver");
        if (task < 0) return -2;
        for (n = 0; n < 40; n++) {
            ode_wait_usec(50000);
            dev = FindAndOpenDevice("depot_nvram");
            if (dev >= 0) break;
        }
    }
    if (dev < 0) return -2;
    /* MountFileSystem reads the existing volume. It does not format it. */
    d = em_volume[0] ? OpenDirectoryPath(em_volume) : 0;
    if (!d) {
        err = MountFileSystem(dev, 0, 0);
        fs = err >= 0 ? (FileSystem *)LookupItem(err) : 0;
        if (fs && fs->fs.n_Name && strlen(fs->fs.n_Name) < 60 &&
            strcmp(fs->fs.n_Name, "NVRAM") && strcmp(fs->fs.n_Name, "nvram")) {
            sprintf(em_volume, "/%s", fs->fs.n_Name);
            d = OpenDirectoryPath(em_volume);
        }
    }
    CloseItem(dev);
    if (!d) return -3;
    CloseDirectory(d);
    return 0;
}

static int em_list(int side)
{
    Directory *d;
    DirectoryEntry e;
    int n = 0;
    int32 result;
    d = OpenDirectoryPath((char *)em_root[side]);
    if (!d) return -1;
    while ((result = ReadDirectory(d, &e)) >= 0) {
        if (e.de_Flags & FILE_IS_DIRECTORY) continue;
        if (n == EM_MAX_FILES) { CloseDirectory(d); return -1; }
        em_entries[n++] = e;
    }
    CloseDirectory(d);
    /* Linked-memory DIRSCAN ends with FileFolio NoFile; legacy directory
     * traversal uses -1. Other failures are not an empty or complete list. */
    return result == -1 || (uint32)result == 0xd556f101UL ? n : -1;
}

static int em_path(char *out, int side, const char *name)
{
    int n;
    for (n = 0; n < FILESYSTEM_MAX_NAME_LEN; n++) {
        if (!name[n]) break;
        if (name[n] == '/' || name[n] == ':' || name[n] == '\\') return -1;
    }
    if (!n || n == FILESYSTEM_MAX_NAME_LEN || !strcmp(name, ".") || !strcmp(name, "..")) return -1;
    sprintf(out, "%s/%s", em_root[side], name);
    return 0;
}

/* Retain the source and refuse overwrite. Whole-block I/O with exact length
 * and file-type preservation; reopen and compare before reporting success. */
static int em_copy(int side, const DirectoryEntry *e)
{
    char src[96], dst[96];
    Item sf = -1, df = -1, sr = -1, dr = -1, created;
    FileStatus ss, ds;
    uint8 *data = 0, *check = 0;
    int32 cap = 0, rounded, blocks, result = -1;
    uint32 bs;
    Directory *dir = 0;
    DirectoryEntry found;
    int listed = 0;
    em_stage("COPY START");
    if (em_path(src, side, e->de_FileName) < 0 || em_path(dst, 1-side, e->de_FileName) < 0)
        return em_fail("INVALID SAVE NAME", 0);
    if (e->de_ByteCount > EM_MAX_BYTES) return em_fail("SOURCE TOO LARGE", e->de_ByteCount);
    df = OpenDiskFile(dst);
    if (df >= 0) { CloseDiskFile(df); return -2; }
    sf = OpenDiskFile(src);
    if (sf < 0) { em_fail("SOURCE OPEN", sf); goto done; }
    sr = CreateIOReq(0, 0, sf, 0);
    if (sr < 0) { em_fail("SOURCE REQUEST", sr); goto done; }
    memset(&ss, 0, sizeof(ss));
    if (em_io(sr, CMD_STATUS, 0, &ss, sizeof(ss), 0, "SOURCE STATUS") < 0) goto done;
    if (ss.fs_ByteCount != e->de_ByteCount) { em_fail("SOURCE SIZE CHANGED", ss.fs_ByteCount); goto done; }
    bs = ss.fs.ds_DeviceBlockSize;
    if (!bs || bs > 4096) { em_fail("SOURCE BLOCK SIZE", bs); goto done; }
    /* Allocate enough for either source or destination rounding. */
    cap = e->de_ByteCount + 4096;
    data = (uint8 *)AllocMem(cap, MEMTYPE_ANY | MEMTYPE_FILL);
    check = (uint8 *)AllocMem(cap, MEMTYPE_ANY | MEMTYPE_FILL);
    if (!data || !check) { em_fail("COPY MEMORY", cap); goto done; }
    rounded = ((e->de_ByteCount + bs - 1) / bs) * bs;
    if (rounded && em_transfer(sr, CMD_READ, data, rounded, bs, "SOURCE READ", side == 1) < 0) goto done;
    /* No file has been changed until the complete source is in memory. */
    created = CreateFile(dst);
    if (created < 0) { em_fail("DEST CREATE", created); goto done; }
    df = OpenDiskFile(dst);
    if (df < 0) { em_fail("DEST OPEN", df); goto done; }
    dr = CreateIOReq(0, 0, df, 0);
    if (dr < 0) { em_fail("DEST REQUEST", dr); goto done; }
    memset(&ds, 0, sizeof(ds));
    if (em_io(dr, CMD_STATUS, 0, &ds, sizeof(ds), 0, "DEST STATUS") < 0) goto done;
    bs = ds.fs.ds_DeviceBlockSize;
    if (!bs || bs > 4096) { em_fail("DEST BLOCK SIZE", bs); goto done; }
    rounded = ((e->de_ByteCount + bs - 1) / bs) * bs;
    blocks = rounded / bs;
    if (blocks > ds.fs.ds_DeviceBlockCount &&
        em_io(dr, FILECMD_ALLOCBLOCKS, blocks-ds.fs.ds_DeviceBlockCount, 0, 0, 0, "DEST ALLOCATE") < 0) goto done;
    /* Clear source block padding before writing a destination with larger blocks. */
    memset(data + e->de_ByteCount, 0, cap - e->de_ByteCount);
    if ((rounded && em_transfer(dr, CMD_WRITE, data, rounded, bs, "DEST WRITE", 1-side == 1) < 0) ||
        em_io(dr, FILECMD_SETEOF, e->de_ByteCount, 0, 0, 0, "DEST SET LENGTH") < 0 ||
        em_io(dr, FILECMD_SETTYPE, e->de_Type, 0, 0, 0, "DEST SET TYPE") < 0) goto done;
    DeleteItem(dr); dr = -1; CloseDiskFile(df); df = OpenDiskFile(dst);
    if (df < 0) { em_fail("VERIFY DEST OPEN", df); goto done; }
    dr = CreateIOReq(0, 0, df, 0);
    if (dr < 0) { em_fail("VERIFY DEST REQUEST", dr); goto done; }
    memset(&ds, 0, sizeof(ds));
    if (em_io(dr, CMD_STATUS, 0, &ds, sizeof(ds), 0, "VERIFY DEST STATUS") < 0) goto done;
    if (ds.fs_ByteCount != e->de_ByteCount) { em_fail("VERIFY LENGTH", ds.fs_ByteCount); goto done; }
    if (ds.fs.ds_DeviceBlockSize != bs) { em_fail("VERIFY BLOCK SIZE", ds.fs.ds_DeviceBlockSize); goto done; }
    if (rounded && em_transfer(dr, CMD_READ, check, rounded, bs, "VERIFY DEST READ", 1-side == 1) < 0) goto done;
    if (memcmp(data, check, e->de_ByteCount)) { em_fail("VERIFY PAYLOAD DIFFERS", 0); goto done; }
    dir = OpenDirectoryPath((char *)em_root[1-side]);
    if (!dir) { em_fail("VERIFY DEST DIRECTORY", 0); goto done; }
    while (ReadDirectory(dir, &found) >= 0)
        if (!strcmp(found.de_FileName, e->de_FileName) && found.de_Type == e->de_Type &&
            found.de_ByteCount == e->de_ByteCount) listed = 1;
    if (listed) result = 0;
    else em_fail("VERIFY NAME LENGTH TYPE", 0);
done:
    if (dir) CloseDirectory(dir);
    if (sr >= 0) DeleteItem(sr); if (dr >= 0) DeleteItem(dr);
    if (sf >= 0) CloseDiskFile(sf); if (df >= 0) CloseDiskFile(df);
    if (data) FreeMem(data, cap); if (check) FreeMem(check, cap);
    /* A failed new copy is retained for inspection; never delete source data. */
    return result;
}

static int em_find_entry(int side, const char *name, DirectoryEntry *entry, const char *stage)
{
    Directory *dir;
    int32 r;
    dir = OpenDirectoryPath((char *)em_root[side]);
    if (!dir) return em_fail(stage, 0);
    while ((r = ReadDirectory(dir, entry)) >= 0) {
        if (!(entry->de_Flags & FILE_IS_DIRECTORY) && !strcmp(entry->de_FileName, name)) {
            CloseDirectory(dir);
            return 0;
        }
    }
    CloseDirectory(dir);
    return em_fail(stage, r);
}

/* Deletion is separate from copy/verify. Bind storage roots when the manager
 * opens, then recheck the root and selected entry after confirmation. Only one
 * selected absolute path reaches DeleteFile; no raw write, format or retry. */
typedef struct {
    int side;
    char root[64];
    DirectoryEntry volume, save;
} EmDelete;
static DirectoryEntry em_delete_roots[2];
static int em_delete_root_valid[2];

static int em_delete_name(const char *name, int limit)
{
    int n;
    for (n = 0; n < limit; n++) {
        if (!name[n]) break;
        /* Portfolio expands aliases and alternatives within components. */
        if ((uint8)name[n] < 32 || name[n] == '/' || name[n] == ':' ||
            name[n] == '\\' || name[n] == '$' || name[n] == '{' ||
            name[n] == '}' || name[n] == '|' || name[n] == '^') return 0;
    }
    return n > 0 && n < limit && strcmp(name, ".") && strcmp(name, "..");
}

static int em_delete_same(const DirectoryEntry *a, const DirectoryEntry *b)
{
    return !strcmp(a->de_FileName, b->de_FileName) &&
        a->de_UniqueIdentifier == b->de_UniqueIdentifier &&
        a->de_Type == b->de_Type && a->de_ByteCount == b->de_ByteCount &&
        a->de_BlockSize == b->de_BlockSize && a->de_BlockCount == b->de_BlockCount &&
        a->de_Location == b->de_Location && a->de_AvatarCount == b->de_AvatarCount &&
        ((a->de_Flags ^ b->de_Flags) & (FILE_IS_DIRECTORY | FILE_IS_READONLY)) == 0;
}

static int em_delete_root(int side, DirectoryEntry *entry)
{
    Directory *dir;
    int32 r;
    const char *root;
    if (side < 0 || side > 1) return -1;
    root = em_root[side];
    if (root[0] != '/' || !em_delete_name(root+1, FILESYSTEM_MAX_NAME_LEN)) return -1;
    if (side && strlen(root) == 6 &&
        (root[1] == 'N' || root[1] == 'n') && (root[2] == 'V' || root[2] == 'v') &&
        (root[3] == 'R' || root[3] == 'r') && (root[4] == 'A' || root[4] == 'a') &&
        (root[5] == 'M' || root[5] == 'm')) return -1;
    dir = OpenDirectoryPath("/");
    if (!dir) return -1;
    while ((r = ReadDirectory(dir, entry)) >= 0) {
        if (!em_delete_name(entry->de_FileName, FILESYSTEM_MAX_NAME_LEN)) continue;
        /* Portfolio path lookup is case-insensitive; internal storage is
         * listed as "nvram" although our path is "/NVRAM". Keep the
         * returned entry unchanged for the subsequent identity checks. */
        if (!strcasecmp(entry->de_FileName, root+1)) {
            CloseDirectory(dir);
            return (entry->de_Flags & FILE_IS_DIRECTORY) &&
                !(entry->de_Flags & FILE_IS_READONLY) ? 0 : -1;
        }
    }
    CloseDirectory(dir);
    return -1;
}

static void em_delete_bind(void)
{
    int side;
    for (side = 0; side < 2; side++)
        em_delete_root_valid[side] = em_delete_root(side, &em_delete_roots[side]) == 0;
}

/* Reject unbounded/malformed names before comparing a freshly read entry. */
static int em_delete_find(int side, const char *name, DirectoryEntry *entry)
{
    Directory *dir = OpenDirectoryPath((char *)em_root[side]);
    if (!dir) return -1;
    while (ReadDirectory(dir, entry) >= 0) {
        if (em_delete_name(entry->de_FileName, FILESYSTEM_MAX_NAME_LEN) &&
            !strcmp(entry->de_FileName, name)) {
            CloseDirectory(dir);
            return 0;
        }
    }
    CloseDirectory(dir);
    return -1;
}

static int em_delete_prepare(int side, const DirectoryEntry *entry, EmDelete *request)
{
    DirectoryEntry fresh;
    if (side < 0 || side > 1 || !entry ||
        !em_delete_name(entry->de_FileName, FILESYSTEM_MAX_NAME_LEN) ||
        (entry->de_Flags & (FILE_IS_DIRECTORY | FILE_IS_READONLY)))
        return em_fail("INVALID DELETE SELECTION", 0);
    if (!em_delete_root_valid[side] || em_delete_root(side, &request->volume) < 0 ||
        !em_delete_same(&request->volume, &em_delete_roots[side]))
        return em_fail("STORAGE ROOT CHANGED", 0);
    if (em_delete_find(side, entry->de_FileName, &fresh) < 0 ||
        !em_delete_same(entry, &fresh))
        return em_fail("SAVE SELECTION CHANGED", 0);
    request->side = side;
    strcpy(request->root, em_root[side]);
    request->save = fresh;
    return 0;
}

static int em_delete_confirm(const EmDelete *request)
{
    int selected = 0, answer = 0;
    uint32 ev;
    char line[64];
    input_flush();
    for (;;) {
        gfx_frame_begin();
        gfx_text(24, 24, "DELETE THIS SAVE?", 0, P_ACCENT);
        gfx_text(24, 52, request->side ? "FROM: EM256 MEMORY UNIT" : "FROM: CONSOLE MEMORY", 0, P_TEXT);
        gfx_text5(24, 68, request->root, 0, P_DIM);
        gfx_text(24, 92, request->save.de_FileName, 32, P_TEXT);
        sprintf(line, "%lu BYTES", (unsigned long)request->save.de_ByteCount);
        gfx_text(24, 108, line, 0, P_DIM);
        gfx_text5(24, 132, "PERMANENT. OTHER STORAGE IS NOT CHANGED.", 0, P_TEXT);
        gfx_rect(selected ? 164 : 24, 156, 120, 16, P_PANEL);
        gfx_text(32, 160, "CANCEL", 0, selected ? P_TEXT : P_ACCENT);
        gfx_text(172, 160, "DELETE", 0, selected ? P_ACCENT : P_TEXT);
        gfx_text5(24, 188, "LEFT/RIGHT: CHOOSE   A: CONFIRM", 0, P_TEXT);
        gfx_text5(24, 200, "B / X / P: CANCEL", 0, P_TEXT);
        gfx_frame_end();
        ev = input_poll(0);
        if (ev & (BTN_B | BTN_X | BTN_P)) break;
        /* A chord cannot move the highlight and confirm a delete together. */
        if (ev & (BTN_LEFT | BTN_RIGHT)) { selected = (ev & BTN_RIGHT) != 0; continue; }
        if (ev & BTN_A) { answer = selected; break; }
    }
    input_flush();
    return answer;
}

static int em_delete_save(const EmDelete *request)
{
    DirectoryEntry root, fresh;
    char path[96];
    int32 result;
    int side = request->side;
    em_stage("DELETE START");
    if (side < 0 || side > 1 || !em_delete_root_valid[side] ||
        strcmp(request->root, em_root[side]) ||
        !em_delete_name(request->save.de_FileName, FILESYSTEM_MAX_NAME_LEN) ||
        em_path(path, side, request->save.de_FileName) < 0)
        return em_fail("DELETE PATH CHANGED", 0);
    if (!em_device_total(side) || em_delete_root(side, &root) < 0 ||
        !em_delete_same(&root, &request->volume) ||
        !em_delete_same(&root, &em_delete_roots[side]))
        return em_fail("DELETE STORAGE CHANGED", 0);
    if (em_delete_find(side, request->save.de_FileName, &fresh) < 0 ||
        !em_delete_same(&fresh, &request->save) ||
        (fresh.de_Flags & (FILE_IS_DIRECTORY | FILE_IS_READONLY)))
        return em_fail("DELETE SAVE CHANGED", 0);
    /* The menu runs no concurrent save operations. Compare immediately before
     * this single public filesystem call, with no automatic retry. */
    result = DeleteFile(path);
    if (result < 0) return em_fail("DELETE FILE FAILED", result);
    return 0;
}

static void em_delete_selected(int side, const DirectoryEntry *entry)
{
    EmDelete request;
    int result;
    char message[96];
    result = em_delete_prepare(side, entry, &request);
    if (result == 0 && !em_delete_confirm(&request)) return;
    if (result == 0) {
        ui_progress("DELETING SAVE", "KEEP THE CONSOLE POWERED ON", -1);
        result = em_delete_save(&request);
    }
    if (result == 0)
        ui_message("SAVE DELETED", side ? "Deleted from EM256. Console memory was not changed." :
                   "Deleted from console. EM256 was not changed.");
    else {
        sprintf(message, "%s. Result %08lX. Check the refreshed list.", em_trace.stage,
                (unsigned long)(uint32)em_trace.result);
        ui_message("SAVE DELETE FAILED", message);
    }
}

/* Inspect two existing saves only. This path has no create, write, allocation
 * of file blocks, metadata update, repair, delete or format operation. */
static int em_verify_existing(int side, const DirectoryEntry *e)
{
    char src[96], dst[96];
    Item sf = -1, df = -1, sr = -1, dr = -1;
    FileStatus ss, ds;
    DirectoryEntry se, de;
    uint8 *data = 0, *check = 0;
    uint32 sbs, dbs;
    int32 cap = 0, rounded, result = -1;
    memset(&em_verify, 0, sizeof(em_verify));
    em_verify.length = em_verify.payload = em_verify.type = -1;
    em_stage("VERIFY START");
    if (em_path(src, side, e->de_FileName) < 0 || em_path(dst, 1-side, e->de_FileName) < 0)
        return em_fail("INVALID SAVE NAME", 0);
    if (em_find_entry(side, e->de_FileName, &se, "SOURCE ENTRY MISSING") < 0 ||
        em_find_entry(1-side, e->de_FileName, &de, "DEST ENTRY MISSING") < 0) goto done;
    em_verify.source_type = se.de_Type;
    em_verify.destination_type = de.de_Type;
    em_verify.type = se.de_Type == de.de_Type;
    sf = OpenDiskFile(src);
    if (sf < 0) { em_fail("SOURCE OPEN", sf); goto done; }
    df = OpenDiskFile(dst);
    if (df < 0) { em_fail("DEST OPEN", df); goto done; }
    sr = CreateIOReq(0, 0, sf, 0);
    if (sr < 0) { em_fail("SOURCE REQUEST", sr); goto done; }
    dr = CreateIOReq(0, 0, df, 0);
    if (dr < 0) { em_fail("DEST REQUEST", dr); goto done; }
    memset(&ss, 0, sizeof(ss)); memset(&ds, 0, sizeof(ds));
    if (em_io(sr, CMD_STATUS, 0, &ss, sizeof(ss), 0, "SOURCE STATUS") < 0 ||
        em_io(dr, CMD_STATUS, 0, &ds, sizeof(ds), 0, "DEST STATUS") < 0) goto done;
    em_verify.source_bytes = ss.fs_ByteCount;
    em_verify.destination_bytes = ds.fs_ByteCount;
    em_verify.length = ss.fs_ByteCount == ds.fs_ByteCount;
    if (ss.fs_ByteCount != se.de_ByteCount || ds.fs_ByteCount != de.de_ByteCount) {
        em_fail("DIRECTORY SIZE CHANGED", 0); goto done;
    }
    /* A different length is a useful comparison result, not a read failure.
     * Do not read beyond either file merely to compare a shared prefix. */
    if (!em_verify.length) { result = 0; goto done; }
    if (ss.fs_ByteCount > EM_MAX_BYTES) { em_fail("SAVE TOO LARGE", ss.fs_ByteCount); goto done; }
    sbs = ss.fs.ds_DeviceBlockSize; dbs = ds.fs.ds_DeviceBlockSize;
    if (!sbs || sbs > 4096) { em_fail("SOURCE BLOCK SIZE", sbs); goto done; }
    if (!dbs || dbs > 4096) { em_fail("DEST BLOCK SIZE", dbs); goto done; }
    cap = ss.fs_ByteCount + 4096;
    data = (uint8 *)AllocMem(cap, MEMTYPE_ANY | MEMTYPE_FILL);
    check = (uint8 *)AllocMem(cap, MEMTYPE_ANY | MEMTYPE_FILL);
    if (!data || !check) { em_fail("VERIFY MEMORY", cap); goto done; }
    rounded = ((ss.fs_ByteCount + sbs - 1) / sbs) * sbs;
    if (rounded && em_transfer(sr, CMD_READ, data, rounded, sbs, "SOURCE READ", side == 1) < 0) goto done;
    rounded = ((ds.fs_ByteCount + dbs - 1) / dbs) * dbs;
    if (rounded && em_transfer(dr, CMD_READ, check, rounded, dbs, "DEST READ", 1-side == 1) < 0) goto done;
    em_verify.payload = memcmp(data, check, ss.fs_ByteCount) == 0;
    result = 0;
done:
    if (sr >= 0) DeleteItem(sr); if (dr >= 0) DeleteItem(dr);
    if (sf >= 0) CloseDiskFile(sf); if (df >= 0) CloseDiskFile(df);
    if (data) FreeMem(data, cap); if (check) FreeMem(check, cap);
    return result;
}

static const char *em_match(int value)
{
    return value < 0 ? "NOT COMPARED" : value ? "MATCH" : "DIFFERENT";
}

/* Fixed lines keep operation names and complete error values visible. */
static void em_report(const char *name, int verify, int result)
{
    char line[64];
    int y;
    uint32 ev;
    input_flush();
    for (;;) {
        gfx_frame_begin();
        gfx_text(24, 12, verify ? "VERIFY EXISTING - READ ONLY" : "SAVE COPY FAILED", 0, P_ACCENT);
        gfx_text(24, 28, name, 35, P_TEXT);
        y = 48;
        if (verify) {
            sprintf(line, "LENGTH  %s", em_match(em_verify.length)); gfx_text(24, y, line, 0, P_TEXT); y += 12;
            sprintf(line, "PAYLOAD %s", em_match(em_verify.payload)); gfx_text(24, y, line, 0, P_TEXT); y += 12;
            sprintf(line, "TYPE    %s", em_match(em_verify.type)); gfx_text(24, y, line, 0, P_TEXT); y += 12;
            if (em_verify.length < 0) strcpy(line, "BYTES NOT AVAILABLE");
            else sprintf(line, "BYTES %lu > %lu", (unsigned long)em_verify.source_bytes,
                         (unsigned long)em_verify.destination_bytes);
            gfx_text(24, y, line, 0, P_DIM); y += 12;
            if (em_verify.type < 0) strcpy(line, "TYPES NOT AVAILABLE");
            else sprintf(line, "TYPE %08lX > %08lX", (unsigned long)em_verify.source_type,
                         (unsigned long)em_verify.destination_type);
            gfx_text(24, y, line, 0, P_DIM); y += 16;
        }
        if (result < 0) {
            sprintf(line, "STOP: %s", em_trace.stage); gfx_text(24, y, line, 0, P_ACCENT); y += 12;
            if (em_trace.is_io) {
                sprintf(line, "DOIO %08lX ERR %08lX", (unsigned long)(uint32)em_trace.result,
                        (unsigned long)(uint32)em_trace.error); gfx_text(24, y, line, 0, P_TEXT); y += 12;
                sprintf(line, "REQ %08lX ACT %08lX", (unsigned long)(uint32)em_trace.requested,
                        (unsigned long)(uint32)em_trace.actual); gfx_text(24, y, line, 0, P_TEXT); y += 12;
                sprintf(line, "CMD %02lX OFF %08lX", (unsigned long)(uint32)em_trace.command,
                        (unsigned long)(uint32)em_trace.offset); gfx_text(24, y, line, 0, P_TEXT); y += 12;
                if (em_trace.repeated) {
                    sprintf(line, "FIRST ACT %08lX", (unsigned long)(uint32)em_trace.first_actual);
                    gfx_text(24, y, line, 0, P_TEXT);
                }
            } else {
                sprintf(line, "RESULT %08lX", (unsigned long)(uint32)em_trace.result);
                gfx_text(24, y, line, 0, P_TEXT);
            }
        }
        gfx_text5(24, 188, verify ? "READ ONLY - NOTHING CHANGED" : "ORIGINAL KEPT. NEW COPY MAY BE INCOMPLETE.", 0, P_TEXT);
        gfx_text5(24, 200, "A/B: BACK", 0, P_TEXT);
        gfx_frame_end(); ev = input_poll(0);
        if (ev & (BTN_A | BTN_B | BTN_X)) break;
    }
    input_flush();
}

void tool_em256(void)
{
    int side = 0, n, pos = 0, first, j, r;
    uint32 ev;
    char line[64];
    ui_progress("FZ-EM256", "CHECKING MEMORY UNIT", -1);
    r = em_mount();
    if (r < 0) {
        ui_message("FZ-EM256", r == -1 ? "Memory unit not found. Connect with power off." :
                   r == -2 ? "Could not load memory-unit driver." :
                   "Cannot mount memory unit. No formatting was attempted.");
        return;
    }
    em_delete_bind();
    n = em_list(side);
    em_space_refresh();
    input_flush();
    for (;;) {
        gfx_frame_begin();
        gfx_text(24, 16, "FZ-EM256 SAVE MANAGER", 0, P_ACCENT);
        gfx_text(24, 40, side ? "MEMORY UNIT > CONSOLE" : "CONSOLE > MEMORY UNIT", 0, P_TEXT);
        em_space_line(0, line); gfx_text5(24, 52, line, 0, P_DIM);
        em_space_line(1, line); gfx_text5(24, 62, line, 0, P_DIM);
        first = (pos / 10) * 10;
        for (j = first; j < n && j < first + 10; j++) {
            if (j == pos) gfx_rect(20, 84+(j-first)*9, 280, 9, P_PANEL);
            gfx_text(24, 84+(j-first)*9, em_entries[j].de_FileName, 35, j == pos ? P_ACCENT : P_TEXT);
        }
        if (n <= 0) gfx_text(24, 84, n < 0 ? "COULD NOT READ FILE LIST" : "NO SAVES", 0, P_DIM);
        if (n > 0) { sprintf(line, "%lu BYTES", (unsigned long)em_entries[pos].de_ByteCount); gfx_text(24, 176, line, 0, P_DIM); }
        gfx_text5(24, 188, "L/R:SWITCH  A:COPY  C:VERIFY  B:BACK", 0, P_TEXT);
        gfx_text5(24, 200, "P:DELETE  X:CLOSE  KB=1024 BYTES", 0, P_DIM);
        gfx_frame_end(); ev = input_poll(0);
        if (ev & (BTN_B | BTN_X)) break;
        if (ev & BTN_P) {
            /* Dedicated delete takes precedence over simultaneous A/C input. */
            if (n > 0) em_delete_selected(side, &em_entries[pos]);
            em_space_refresh(); n = em_list(side); pos = 0;
            input_flush();
            continue;
        }
        if (ev & (BTN_LEFT | BTN_RIGHT)) { side = 1-side; pos = 0; n = em_list(side); em_space_refresh(); continue; }
        if ((ev & BTN_UP) && pos > 0) pos--;
        if ((ev & BTN_DOWN) && pos+1 < n) pos++;
        if ((ev & BTN_A) && n > 0 && ui_confirm("COPY SAVE?", em_entries[pos].de_FileName)) {
            ui_progress("COPYING SAVE", "KEEP THE CONSOLE POWERED ON", -1);
            r = em_copy(side, &em_entries[pos]);
            if (r == 0) ui_message("SAVE COPY", "Copy verified. Original retained.");
            else if (r == -2) ui_message("SAVE COPY", "Destination already exists. Nothing changed. C verifies it without writing.");
            else em_report(em_entries[pos].de_FileName, 0, r);
            em_space_refresh(); n = em_list(side); if (pos >= n) pos = n > 0 ? n-1 : 0;
        } else if ((ev & BTN_C) && n > 0) {
            ui_progress("VERIFY EXISTING", "READ ONLY - NOTHING CHANGED", -1);
            r = em_verify_existing(side, &em_entries[pos]);
            em_report(em_entries[pos].de_FileName, 1, r);
        }
    }
    input_flush();
}
#else
void tool_em256(void) { ui_message("FZ-EM256", "Physical memory unit required."); }
#endif
