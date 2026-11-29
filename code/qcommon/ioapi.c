/* ioapi.c -- IO base function header for compress/uncompress .zip
   files using zlib + zip or unzip API

   Version 1.01e, February 12th, 2005

   Copyright (C) 1998-2005 Gilles Vollant
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef USE_LOCAL_HEADERS
#include "../zlib/zlib.h"
#else
#include <zlib.h>
#endif

#include "ioapi.h"
#ifdef __PSP2__
#include "../psp2/psp2_vstat.h"
#endif



/* I've found an old Unix (a SunOS 4.1.3_U1) without all SEEK_* defined.... */

#ifndef SEEK_CUR
#define SEEK_CUR    1
#endif

#ifndef SEEK_END
#define SEEK_END    2
#endif

#ifndef SEEK_SET
#define SEEK_SET    0
#endif

voidpf ZCALLBACK fopen_file_func OF((
   voidpf opaque,
   const char* filename,
   int mode));

uLong ZCALLBACK fread_file_func OF((
   voidpf opaque,
   voidpf stream,
   void* buf,
   uLong size));

uLong ZCALLBACK fwrite_file_func OF((
   voidpf opaque,
   voidpf stream,
   const void* buf,
   uLong size));

long ZCALLBACK ftell_file_func OF((
   voidpf opaque,
   voidpf stream));

long ZCALLBACK fseek_file_func OF((
   voidpf opaque,
   voidpf stream,
   uLong offset,
   int origin));

int ZCALLBACK fclose_file_func OF((
   voidpf opaque,
   voidpf stream));

int ZCALLBACK ferror_file_func OF((
   voidpf opaque,
   voidpf stream));


voidpf ZCALLBACK fopen_file_func (opaque, filename, mode)
   voidpf opaque;
   const char* filename;
   int mode;
{
    FILE* file = NULL;
    const char* mode_fopen = NULL;
    if ((mode & ZLIB_FILEFUNC_MODE_READWRITEFILTER)==ZLIB_FILEFUNC_MODE_READ)
        mode_fopen = "rb";
    else
    if (mode & ZLIB_FILEFUNC_MODE_EXISTING)
        mode_fopen = "r+b";
    else
    if (mode & ZLIB_FILEFUNC_MODE_CREATE)
        mode_fopen = "wb";

    if ((filename!=NULL) && (mode_fopen != NULL))
#if 1 // FIXME?: code/qcommon/files.c should use unzOpen2() but it would need to duplicate this whole file to stay outside the unzip API for no particular benefit.
    {
        extern FILE *Sys_FOpen( const char *ospath, const char *mode );
        file = Sys_FOpen(filename, mode_fopen);
    }
#else
        file = fopen(filename, mode_fopen);
#endif
    return file;
}


uLong ZCALLBACK fread_file_func (opaque, stream, buf, size)
   voidpf opaque;
   voidpf stream;
   void* buf;
   uLong size;
{
    uLong ret;
#ifdef __PSP2__
    VSTAT_BEGIN();
    ret = (uLong)fread(buf, 1, (size_t)size, (FILE *)stream);
    VSTAT_END(VS_IORD, ret);
#else
    ret = (uLong)fread(buf, 1, (size_t)size, (FILE *)stream);
#endif
    return ret;
}


uLong ZCALLBACK fwrite_file_func (opaque, stream, buf, size)
   voidpf opaque;
   voidpf stream;
   const void* buf;
   uLong size;
{
    uLong ret;
    ret = (uLong)fwrite(buf, 1, (size_t)size, (FILE *)stream);
    return ret;
}

long ZCALLBACK ftell_file_func (opaque, stream)
   voidpf opaque;
   voidpf stream;
{
    long ret;
    ret = ftell((FILE *)stream);
    return ret;
}

long ZCALLBACK fseek_file_func (opaque, stream, offset, origin)
   voidpf opaque;
   voidpf stream;
   uLong offset;
   int origin;
{
    int fseek_origin=0;
    long ret;
    switch (origin)
    {
    case ZLIB_FILEFUNC_SEEK_CUR :
        fseek_origin = SEEK_CUR;
        break;
    case ZLIB_FILEFUNC_SEEK_END :
        fseek_origin = SEEK_END;
        break;
    case ZLIB_FILEFUNC_SEEK_SET :
        fseek_origin = SEEK_SET;
        break;
    default: return -1;
    }
    ret = 0;
#ifdef __PSP2__
    {
        VSTAT_BEGIN();
        fseek((FILE *)stream, offset, fseek_origin);
        VSTAT_END(VS_IOSEEK, 0);
    }
#else
    fseek((FILE *)stream, offset, fseek_origin);
#endif
    return ret;
}

int ZCALLBACK fclose_file_func (opaque, stream)
   voidpf opaque;
   voidpf stream;
{
    int ret;
    ret = fclose((FILE *)stream);
    return ret;
}

int ZCALLBACK ferror_file_func (opaque, stream)
   voidpf opaque;
   voidpf stream;
{
    int ret;
    ret = ferror((FILE *)stream);
    return ret;
}

#ifdef __PSP2__
/*
PS Vita: pk3 archives are read with sceIoPread at absolute offsets through a small cache of
our own instead of stdio. newlib's fseek refilled a whole st_blksize block on every seek,
and unzip seeks before nearly every read (and parses zip headers byte by byte): about
1.8 ms per seek and 6-18 s per level load on the memory card. Here a seek only sets the
position; data is read when needed, in VCACHE_SIZE blocks (large requests go straight to
the caller's buffer). Read-only; handles shared via unzDupShared share one vfile.
*/
#include <psp2/io/fcntl.h>

#define VCACHE_SIZE (16 * 1024)

typedef struct {
    SceUID   fd;
    int64_t  pos, size;
    int64_t  cstart;          /* file offset of cache[0] */
    int      clen;            /* valid bytes in cache */
    int      err;
    unsigned char cache[VCACHE_SIZE];
} vfile_t;

static voidpf ZCALLBACK vopen_file_func (voidpf opaque, const char* filename, int mode)
{
    vfile_t *v;
    SceUID fd;
    (void)opaque;
    if (filename == NULL || (mode & ZLIB_FILEFUNC_MODE_READWRITEFILTER) != ZLIB_FILEFUNC_MODE_READ)
        return NULL;                       /* the engine only reads zip files */
    fd = sceIoOpen(filename, SCE_O_RDONLY, 0);
    if (fd < 0)
        return NULL;
    v = (vfile_t *)malloc(sizeof(vfile_t));
    if (v == NULL) { sceIoClose(fd); return NULL; }
    v->fd = fd;
    v->pos = 0;
    v->size = sceIoLseek(fd, 0, SCE_SEEK_END);
    v->cstart = 0;
    v->clen = 0;
    v->err = v->size < 0;
    return v;
}

static uLong ZCALLBACK vread_file_func (voidpf opaque, voidpf stream, void* buf, uLong size)
{
    vfile_t *v = (vfile_t *)stream;
    unsigned char *out = (unsigned char *)buf;
    uLong total = 0;
    VSTAT_BEGIN();
    (void)opaque;
    while (size > 0) {
        if (v->pos >= v->cstart && v->pos < v->cstart + v->clen) {
            int64_t avail = v->cstart + v->clen - v->pos;
            uLong n = (uLong)(avail < (int64_t)size ? avail : (int64_t)size);
            memcpy(out, v->cache + (v->pos - v->cstart), n);
            out += n; v->pos += n; total += n; size -= n;
        } else if (size >= VCACHE_SIZE) {
            SceSSize n = sceIoPread(v->fd, out, size, v->pos);
            if (n <= 0) { if (n < 0) v->err = 1; break; }
            out += n; v->pos += n; total += (uLong)n; size -= (uLong)n;
        } else {
            SceSSize n;
            v->cstart = v->pos & ~(int64_t)4095;          /* sector-aligned block */
            n = sceIoPread(v->fd, v->cache, VCACHE_SIZE, v->cstart);
            if (n < 0) v->err = 1;
            v->clen = n > 0 ? (int)n : 0;
            if (v->pos >= v->cstart + v->clen) break;     /* end of file */
        }
    }
    VSTAT_END(VS_IORD, total);
    return total;
}

static uLong ZCALLBACK vwrite_file_func (voidpf opaque, voidpf stream, const void* buf, uLong size)
{
    (void)opaque; (void)stream; (void)buf; (void)size;
    return 0;
}

static long ZCALLBACK vtell_file_func (voidpf opaque, voidpf stream)
{
    (void)opaque;
    return (long)((vfile_t *)stream)->pos;
}

static long ZCALLBACK vseek_file_func (voidpf opaque, voidpf stream, uLong offset, int origin)
{
    vfile_t *v = (vfile_t *)stream;
    int64_t np;
    (void)opaque;
    switch (origin) {
    case ZLIB_FILEFUNC_SEEK_CUR: np = v->pos + (int64_t)(long)offset; break;
    case ZLIB_FILEFUNC_SEEK_END: np = v->size + (int64_t)(long)offset; break;
    case ZLIB_FILEFUNC_SEEK_SET: np = (int64_t)offset; break;
    default: return -1;
    }
    if (np < 0) return -1;
    v->pos = np;
    vstat_n[VS_IOSEEK]++;
    return 0;
}

static int ZCALLBACK vclose_file_func (voidpf opaque, voidpf stream)
{
    vfile_t *v = (vfile_t *)stream;
    (void)opaque;
    sceIoClose(v->fd);
    free(v);
    return 0;
}

static int ZCALLBACK verror_file_func (voidpf opaque, voidpf stream)
{
    (void)opaque;
    return ((vfile_t *)stream)->err;
}
#endif

void fill_fopen_filefunc (pzlib_filefunc_def)
  zlib_filefunc_def* pzlib_filefunc_def;
{
#ifdef __PSP2__
    pzlib_filefunc_def->zopen_file = vopen_file_func;
    pzlib_filefunc_def->zread_file = vread_file_func;
    pzlib_filefunc_def->zwrite_file = vwrite_file_func;
    pzlib_filefunc_def->ztell_file = vtell_file_func;
    pzlib_filefunc_def->zseek_file = vseek_file_func;
    pzlib_filefunc_def->zclose_file = vclose_file_func;
    pzlib_filefunc_def->zerror_file = verror_file_func;
    pzlib_filefunc_def->opaque = NULL;
    return;
#endif
    pzlib_filefunc_def->zopen_file = fopen_file_func;
    pzlib_filefunc_def->zread_file = fread_file_func;
    pzlib_filefunc_def->zwrite_file = fwrite_file_func;
    pzlib_filefunc_def->ztell_file = ftell_file_func;
    pzlib_filefunc_def->zseek_file = fseek_file_func;
    pzlib_filefunc_def->zclose_file = fclose_file_func;
    pzlib_filefunc_def->zerror_file = ferror_file_func;
    pzlib_filefunc_def->opaque = NULL;
}
