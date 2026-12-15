#include "iso.h"
#include "util.h"

#include <pspkernel.h>
#include <string.h>
#include <zlib.h>

#define SECTOR 2048

struct IsoImage {
    SceUID fd;
    int    cso;
    u32    total;      /* uncompressed size in bytes */
    u32    block_size;
    u32    align;
    u32    nblocks;
    /* CSO single-block cache */
    int    cached_block;
    u8    *block;      /* block_size bytes */
    u8    *zbuf;       /* compressed scratch */
    u32    zbuf_size;
};

static voidpf z_alloc(voidpf op, uInt n, uInt sz) { (void)op; return xmalloc((size_t)n * sz); }
static void   z_free(voidpf op, voidpf p) { (void)op; xfree(p); }

IsoImage *iso_open(const char *path)
{
    SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) return NULL;

    IsoImage *img = xcalloc(1, sizeof(IsoImage));
    if (!img) { sceIoClose(fd); return NULL; }
    img->fd = fd;
    img->cached_block = -1;

    u8 hdr[24];
    if (sceIoRead(fd, hdr, sizeof(hdr)) != sizeof(hdr)) goto fail;

    if (memcmp(hdr, "CISO", 4) == 0) {
        u64 total;
        memcpy(&total, hdr + 8, 8);
        u32 bs;
        memcpy(&bs, hdr + 16, 4);
        if (bs == 0 || bs > 0x10000 || total == 0 || total > 0xFFFFFFFFull) goto fail;
        img->cso = 1;
        img->total = (u32)total;
        img->block_size = bs;
        img->align = hdr[21];
        img->nblocks = (u32)((total + bs - 1) / bs);
        img->block = xmalloc(bs);
        img->zbuf_size = bs * 2 + 64;
        img->zbuf = xmalloc(img->zbuf_size);
        if (!img->block || !img->zbuf) goto fail;
    } else {
        SceOff end = sceIoLseek(fd, 0, PSP_SEEK_END);
        if (end <= 0) goto fail;
        img->total = (u32)end;
        img->block_size = SECTOR;
    }
    return img;

fail:
    iso_close(img);
    return NULL;
}

void iso_close(IsoImage *img)
{
    if (!img) return;
    if (img->fd >= 0) sceIoClose(img->fd);
    xfree(img->block);
    xfree(img->zbuf);
    xfree(img);
}

static int cso_load_block(IsoImage *img, u32 blk)
{
    if ((int)blk == img->cached_block) return 0;
    if (blk >= img->nblocks) return -1;

    u32 idx[2];
    sceIoLseek(img->fd, 24 + (SceOff)blk * 4, PSP_SEEK_SET);
    if (sceIoRead(img->fd, idx, 8) != 8) return -1;

    int plain = (idx[0] & 0x80000000u) != 0;
    SceOff pos = (SceOff)(idx[0] & 0x7FFFFFFFu) << img->align;
    SceOff next = (SceOff)(idx[1] & 0x7FFFFFFFu) << img->align;
    u32 csize = (next > pos) ? (u32)(next - pos) : img->block_size;
    if (csize > img->zbuf_size) csize = img->zbuf_size;

    sceIoLseek(img->fd, pos, PSP_SEEK_SET);
    if (plain) {
        if (sceIoRead(img->fd, img->block, img->block_size) < (int)img->block_size) return -1;
    } else {
        int got = sceIoRead(img->fd, img->zbuf, csize);
        if (got <= 0) return -1;
        z_stream zs;
        memset(&zs, 0, sizeof(zs));
        zs.zalloc = z_alloc;
        zs.zfree = z_free;
        if (inflateInit2(&zs, -15) != Z_OK) return -1;
        zs.next_in = img->zbuf;
        zs.avail_in = got;
        zs.next_out = img->block;
        zs.avail_out = img->block_size;
        int r = inflate(&zs, Z_FINISH);
        inflateEnd(&zs);
        if (r != Z_STREAM_END && zs.avail_out != 0) return -1;
    }
    img->cached_block = (int)blk;
    return 0;
}

int iso_read(IsoImage *img, u32 offset, void *buf, u32 len)
{
    if (!img || offset >= img->total) return -1;
    if (offset + len > img->total) len = img->total - offset;

    if (!img->cso) {
        sceIoLseek(img->fd, offset, PSP_SEEK_SET);
        return sceIoRead(img->fd, buf, len) == (int)len ? (int)len : -1;
    }

    u8 *out = buf;
    u32 done = 0;
    while (done < len) {
        u32 pos = offset + done;
        u32 blk = pos / img->block_size;
        u32 in = pos % img->block_size;
        if (cso_load_block(img, blk) < 0) return -1;
        u32 n = img->block_size - in;
        if (n > len - done) n = len - done;
        memcpy(out + done, img->block + in, n);
        done += n;
    }
    return (int)len;
}

static u32 rd32(const u8 *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32)p[3] << 24); }

/* Find name inside the directory extent; returns 0 and fills lba/size. */
static int dir_lookup(IsoImage *img, u32 dir_lba, u32 dir_size, const char *name, int name_len,
                      u32 *lba, u32 *size)
{
    u8 sec[SECTOR];
    for (u32 off = 0; off < dir_size; off += SECTOR) {
        if (iso_read(img, dir_lba * SECTOR + off, sec, SECTOR) < 0) return -1;
        u32 p = 0;
        while (p < SECTOR) {
            u8 rlen = sec[p];
            if (rlen == 0) break; /* records never cross sectors: go to next */
            if (p + rlen > SECTOR || rlen < 34) break;
            u8 nlen = sec[p + 32];
            const char *rn = (const char *)&sec[p + 33];
            int cmp_len = nlen;
            for (int i = 0; i < nlen; i++)
                if (rn[i] == ';') { cmp_len = i; break; }
            if (cmp_len == name_len && strncasecmp(rn, name, name_len) == 0) {
                *lba = rd32(&sec[p + 2]);
                *size = rd32(&sec[p + 10]);
                return 0;
            }
            p += rlen;
        }
    }
    return -1;
}

int iso_find(IsoImage *img, const char *path, u32 *offset, u32 *size)
{
    u8 pvd[SECTOR];
    if (iso_read(img, 16 * SECTOR, pvd, SECTOR) < 0) return -1;
    if (pvd[0] != 1 || memcmp(pvd + 1, "CD001", 5) != 0) return -1;

    const u8 *root = pvd + 156;
    u32 lba = rd32(root + 2), sz = rd32(root + 10);

    const char *p = path;
    while (*p) {
        const char *slash = strchr(p, '/');
        int n = slash ? (int)(slash - p) : (int)strlen(p);
        if (dir_lookup(img, lba, sz, p, n, &lba, &sz) < 0) return -1;
        if (!slash) break;
        p = slash + 1;
    }
    *offset = lba * SECTOR;
    *size = sz;
    return 0;
}

void *iso_load(IsoImage *img, const char *path, int max_size, int *size_out)
{
    u32 off, sz;
    if (iso_find(img, path, &off, &sz) < 0 || sz == 0 || (int)sz > max_size) return NULL;
    u8 *buf = xmalloc(sz);
    if (!buf) return NULL;
    if (iso_read(img, off, buf, sz) != (int)sz) { xfree(buf); return NULL; }
    if (size_out) *size_out = (int)sz;
    return buf;
}
