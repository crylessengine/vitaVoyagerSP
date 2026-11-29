// bink_ff.c — FFmpeg Bink (.bik) backend for the engine cinematic system (PS Vita).
//
// The Vita has no hardware decoder for Bink, so the original videos are decoded in software,
// on a worker thread on a core the game barely uses (SCE_KERNEL_CPU_MASK_USER_2):
//   - the worker reads the .bik straight from the memory card with its own file descriptor
//     (sceIoPread at the member's offset inside the pk3, see FS_VitaFileRange) because the
//     engine FS is single-threaded; deflate-compressed members are read into memory instead;
//   - it decodes video into a small queue of RGBA frames (scaled to a power of two for
//     DrawStretchRaw) and audio into an S16 FIFO;
//   - the game thread (Bink_Update) only picks the frame that is due, copies it to the
//     display buffer and feeds the audio FIFO to S_RawSamples (the mixer is not thread-safe).
// cl_cin.c branches here on the .bik extension. vita_video 2 plays a converted MP4 in
// hardware instead when one exists (sp/vita_movie.c).
#include "bink_ff.h"
#include "../code/qcommon/q_shared.h"   // qboolean/byte/fileHandle_t/Q_stricmp/Q_strncpyz

#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <vitasdk.h>

#include "libavformat/avformat.h"
#include "libavcodec/avcodec.h"
#include "libavutil/imgutils.h"
#include "libswscale/swscale.h"

// FFmpeg version policy: builds against libavcodec 58 (FFmpeg 4.4) and newer. The one
// incompatible change used here is the audio channel count (ch_layout in libavcodec 59.24+).

#include "sp_log.h"                        // efsp.log on the Vita
#define BLOG(...) SP_LogI( "bink", __VA_ARGS__ )

// engine services
extern long FS_ReadFile( const char *qpath, void **buffer );
extern void FS_FreeFile( void *buffer );
extern qboolean FS_VitaFileRange( const char *qpath, char *ospath, int ospathSize, long *offset, long *length );
extern void S_RawSamples( int stream, int samples, int rate, int width, int channels,
                          const byte *data, float volume, int entityNum );
extern void S_Update( void );        // refresh the DMA consume clock
extern int  s_soundtime;             // DMA consume clock (sample pairs)
extern int  s_rawend[];              // raw stream write head; [0] = our stream
extern int  Sys_Milliseconds( void );
extern int  Cvar_VariableIntegerValue( const char *name );
extern void *Cvar_Get( const char *name, const char *value, int flags );
extern void Cvar_Set( const char *name, const char *value );

// Hold the raw-audio ring this far ahead of the DMA clock (sample pairs) so a short stall
// never starves the mixer. ~6000 pairs ≈ 125 ms @48k.
#define BINK_RAW_CUSHION 6000

#define MAX_BINK_HANDLES 16
#define AVIO_BUFSZ       (32*1024)
#define NUM_SLOTS        3                  // decoded video frames queued ahead
#define AFIFO_FRAMES     65536              // audio FIFO capacity in sample frames (~1.5 s @44.1k)

typedef struct {
    qboolean         inUse;
    char             name[256];

    // input: own descriptor (contiguous file range) or an in-memory copy
    SceUID           fd;
    long             base, fileLen, pos;
    byte            *mem;

    AVFormatContext *fmt;
    AVIOContext     *avio;
    unsigned char   *avioBuf;
    AVCodecContext  *vdec, *adec;
    int              vstream, astream;
    AVFrame         *vframe, *aframe;
    AVPacket        *pkt;
    struct SwsContext *sws;

    double           fps;
    int              srcW, srcH;     // native bink frame size
    int              dstW, dstH;     // power-of-two RGBA buffer size
    byte            *rgba;           // display buffer handed to the renderer
    int              channels, rate; // audio format

    // worker -> main queues (single producer, single consumer)
    byte            *slot[NUM_SLOTS];
    long             slotIndex[NUM_SLOTS];
    volatile unsigned vw, vr;        // video write / read counters
    int16_t         *afifo;          // AFIFO_FRAMES * channels
    volatile unsigned aw, ar;        // audio write / read counters (sample frames)
    long             framesDecoded;  // worker-side count of decoded video frames
    volatile int     eof;            // worker reached the end of the file
    volatile int     stop;           // main asks the worker to exit
    volatile int     wantAudio;      // decode audio (cinematic is not silent)
    SceUID           thread;
    int              started;

    // main side
    int              audioPrimed;
    int              endMsec;
    int              openMsec;       // Sys_Milliseconds at the first update (watchdog)
    int              firstFrameMsec; // time to the first shown frame, 0 = none yet
    int              nextLogMsec;    // progress log during the first seconds
    volatile int     workerAlive;    // set by the worker once it runs
    // stats (written by the worker, read by main at close)
    uint64_t         decUs, decMaxUs;
    long             shown, skipped;
} binkHandle_t;

static binkHandle_t g_bink[MAX_BINK_HANDLES];

// ---- AVIO: sceIoPread on the file range, or the in-memory copy ----
static int bink_avio_read( void *opaque, uint8_t *buf, int size ) {
    binkHandle_t *b = (binkHandle_t *)opaque;
    long left = b->fileLen - b->pos;
    int n;
    if ( left <= 0 ) return AVERROR_EOF;
    if ( size > left ) size = (int)left;
    if ( b->mem ) {
        memcpy( buf, b->mem + b->pos, size );
        n = size;
    } else {
        n = (int)sceIoPread( b->fd, buf, size, (SceOff)( b->base + b->pos ) );
        if ( n <= 0 ) return AVERROR_EOF;
    }
    b->pos += n;
    return n;
}
static int64_t bink_avio_seek( void *opaque, int64_t off, int whence ) {
    binkHandle_t *b = (binkHandle_t *)opaque;
    long np;
    whence &= ~AVSEEK_FORCE;
    if ( whence == AVSEEK_SIZE ) return (int64_t)b->fileLen;
    if      ( whence == SEEK_SET ) np = (long)off;
    else if ( whence == SEEK_CUR ) np = b->pos + (long)off;
    else                            np = b->fileLen + (long)off;   // SEEK_END
    if ( np < 0 ) return -1;
    b->pos = np;
    return (int64_t)np;
}

static int next_pow2( int v ) { int p = 1; while ( p < v ) p <<= 1; return p; }

int Bink_IsBinkFile( const char *name ) {
    size_t n = name ? strlen( name ) : 0;
    return ( n > 4 && !Q_stricmp( name + n - 4, ".bik" ) ) ? 1 : 0;
}

static void bink_stop_worker( binkHandle_t *b ) {
    if ( b->thread > 0 ) {
        b->stop = 1;
        sceKernelWaitThreadEnd( b->thread, NULL, NULL );
        sceKernelDeleteThread( b->thread );
        b->thread = 0;
    }
    b->stop = 0;
    b->started = 0;
}

static void bink_free( binkHandle_t *b ) {
    int i;
    bink_stop_worker( b );
    if ( b->inUse && b->shown + b->skipped > 0 )
        BLOG( "close %s: %ld frames shown, %ld skipped, decode avg %.1f ms max %.1f ms",
            b->name, b->shown, b->skipped,
            b->framesDecoded ? b->decUs / 1000.0 / b->framesDecoded : 0.0, b->decMaxUs / 1000.0 );
    if ( b->sws )    { sws_freeContext( b->sws ); b->sws = NULL; }
    if ( b->vframe ) av_frame_free( &b->vframe );
    if ( b->aframe ) av_frame_free( &b->aframe );
    if ( b->pkt )    av_packet_free( &b->pkt );
    if ( b->vdec )   avcodec_free_context( &b->vdec );
    if ( b->adec )   avcodec_free_context( &b->adec );
    if ( b->fmt )    avformat_close_input( &b->fmt );
    if ( b->avio )   { av_freep( &b->avio->buffer ); avio_context_free( &b->avio ); }
    if ( b->rgba )   free( b->rgba );
    for ( i = 0; i < NUM_SLOTS; i++ ) if ( b->slot[i] ) free( b->slot[i] );
    if ( b->afifo )  free( b->afifo );
    if ( b->mem )    FS_FreeFile( b->mem );
    if ( b->fd > 0 ) sceIoClose( b->fd );
    memset( b, 0, sizeof( *b ) );
}

static qboolean bink_setup( binkHandle_t *b, const char *name ) {
    char ospath[MAX_OSPATH];
    long off = 0, len = 0;
    int i;

    if ( FS_VitaFileRange( name, ospath, sizeof( ospath ), &off, &len ) && len > 0 ) {
        b->fd = sceIoOpen( ospath, SCE_O_RDONLY, 0 );
        if ( b->fd <= 0 ) { b->fd = 0; BLOG( "open failed: %s (%s)", name, ospath ); return qfalse; }
        b->base = off;
        b->fileLen = len;
    } else {
        void *buf = NULL;
        len = FS_ReadFile( name, &buf );            // compressed in the pk3: read it all now
        if ( len <= 0 || !buf ) { BLOG( "open failed: %s", name ); return qfalse; }
        b->mem = (byte *)buf;
        b->fileLen = len;
    }
    b->pos = 0;

    b->avioBuf = (unsigned char *)av_malloc( AVIO_BUFSZ );
    b->avio = avio_alloc_context( b->avioBuf, AVIO_BUFSZ, 0, b, bink_avio_read, NULL, bink_avio_seek );
    b->fmt = avformat_alloc_context();
    b->fmt->pb = b->avio;
    b->fmt->flags |= AVFMT_FLAG_CUSTOM_IO;

    if ( avformat_open_input( &b->fmt, NULL, NULL, NULL ) < 0 ) { BLOG( "avformat_open_input failed: %s", name ); return qfalse; }
    if ( avformat_find_stream_info( b->fmt, NULL ) < 0 )        { BLOG( "find_stream_info failed: %s", name ); return qfalse; }

    b->vstream = b->astream = -1;
    for ( unsigned s = 0; s < b->fmt->nb_streams; s++ ) {
        enum AVMediaType t = b->fmt->streams[s]->codecpar->codec_type;
        if ( t == AVMEDIA_TYPE_VIDEO && b->vstream < 0 ) b->vstream = s;
        else if ( t == AVMEDIA_TYPE_AUDIO && b->astream < 0 ) b->astream = s;
    }
    if ( b->vstream < 0 ) { BLOG( "no video stream: %s", name ); return qfalse; }

    AVStream *vs = b->fmt->streams[b->vstream];
    const AVCodec *vc = avcodec_find_decoder( vs->codecpar->codec_id );
    if ( !vc ) { BLOG( "no video decoder" ); return qfalse; }
    b->vdec = avcodec_alloc_context3( vc );
    avcodec_parameters_to_context( b->vdec, vs->codecpar );
    if ( avcodec_open2( b->vdec, vc, NULL ) < 0 ) { BLOG( "video open2 failed" ); return qfalse; }

    b->srcW = b->vdec->width;
    b->srcH = b->vdec->height;
    AVRational fr = av_guess_frame_rate( b->fmt, vs, NULL );
    b->fps = ( fr.num && fr.den ) ? av_q2d( fr ) : 15.0;

    if ( b->astream >= 0 ) {
        AVStream *as = b->fmt->streams[b->astream];
        const AVCodec *ac = avcodec_find_decoder( as->codecpar->codec_id );
        if ( ac ) {
            b->adec = avcodec_alloc_context3( ac );
            avcodec_parameters_to_context( b->adec, as->codecpar );
            if ( avcodec_open2( b->adec, ac, NULL ) < 0 ) { avcodec_free_context( &b->adec ); b->adec = NULL; }
        }
    }
    if ( b->adec ) {
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(59, 24, 100)
        b->channels = b->adec->ch_layout.nb_channels;
#else
        b->channels = b->adec->channels;
#endif
        if ( b->channels < 1 ) b->channels = 1;
        if ( b->channels > 2 ) b->channels = 2;   // Bink cutscenes are mono/stereo
        b->rate = b->adec->sample_rate;
        b->afifo = (int16_t *)malloc( sizeof( int16_t ) * AFIFO_FRAMES * b->channels );
        if ( !b->afifo ) { avcodec_free_context( &b->adec ); b->adec = NULL; }
    }

    b->dstW = next_pow2( b->srcW ); if ( b->dstW > 1024 ) b->dstW = 1024;
    b->dstH = next_pow2( b->srcH ); if ( b->dstH > 1024 ) b->dstH = 1024;
    b->rgba = (byte *)calloc( 1, (size_t)b->dstW * b->dstH * 4 );
    for ( i = 0; i < NUM_SLOTS; i++ )
        b->slot[i] = (byte *)malloc( (size_t)b->dstW * b->dstH * 4 );

    b->sws = sws_getContext( b->srcW, b->srcH, b->vdec->pix_fmt,
                             b->dstW, b->dstH, AV_PIX_FMT_RGBA,
                             SWS_FAST_BILINEAR, NULL, NULL, NULL );
    b->vframe = av_frame_alloc();
    b->aframe = av_frame_alloc();
    b->pkt    = av_packet_alloc();
    if ( !b->rgba || !b->slot[NUM_SLOTS - 1] || !b->sws || !b->vframe || !b->pkt ) { BLOG( "alloc failed" ); return qfalse; }

    BLOG( "open %s  %dx%d -> %dx%d  %.2ffps  audio=%d  %s", name, b->srcW, b->srcH, b->dstW, b->dstH,
        b->fps, b->adec != NULL, b->mem ? "(in memory)" : "(streamed, decode thread)" );
    return qtrue;
}

// ---- worker ----
static void bink_push_audio( binkHandle_t *b ) {
    AVFrame *f = b->aframe;
    int ch = b->channels, ns = f->nb_samples, i, c;
    int planar = av_sample_fmt_is_planar( b->adec->sample_fmt );
    for ( i = 0; i < ns; i++ ) {
        int16_t *dst;
        if ( b->aw - b->ar >= AFIFO_FRAMES ) return;          // full: drop (should not happen)
        dst = b->afifo + ( b->aw % AFIFO_FRAMES ) * ch;
        for ( c = 0; c < ch; c++ ) {
            float v = planar ? ( (const float *)f->data[c] )[i] : ( (const float *)f->data[0] )[i * ch + c];
            int s = (int)( v * 32767.0f );
            dst[c] = (int16_t)( s > 32767 ? 32767 : s < -32768 ? -32768 : s );
        }
        __sync_synchronize();
        b->aw++;
    }
}

static int bink_worker( SceSize args, void *argp ) {
    binkHandle_t *b = *(binkHandle_t **)argp;
    (void)args;
    b->workerAlive = 1;
    while ( !b->stop ) {
        if ( b->eof || b->vw - b->vr >= NUM_SLOTS ) {           // queue full: wait for main
            sceKernelDelayThread( 2000 );
            continue;
        }
        if ( av_read_frame( b->fmt, b->pkt ) < 0 ) { b->eof = 1; continue; }
        if ( b->pkt->stream_index == b->vstream ) {
            if ( avcodec_send_packet( b->vdec, b->pkt ) == 0 ) {
                while ( avcodec_receive_frame( b->vdec, b->vframe ) == 0 ) {
                    uint64_t t0 = sceKernelGetProcessTimeWide(), dt;
                    unsigned w = b->vw % NUM_SLOTS;
                    uint8_t *dst[4] = { b->slot[w], NULL, NULL, NULL };
                    int      lin[4] = { b->dstW * 4, 0, 0, 0 };
                    sws_scale( b->sws, (const uint8_t * const *)b->vframe->data,
                               b->vframe->linesize, 0, b->srcH, dst, lin );
                    b->slotIndex[w] = b->framesDecoded++;
                    dt = sceKernelGetProcessTimeWide() - t0;
                    b->decUs += dt;
                    if ( dt > b->decMaxUs ) b->decMaxUs = dt;
                    __sync_synchronize();
                    b->vw++;
                }
            }
        } else if ( b->adec && b->wantAudio && b->pkt->stream_index == b->astream ) {
            if ( avcodec_send_packet( b->adec, b->pkt ) == 0 ) {
                while ( avcodec_receive_frame( b->adec, b->aframe ) == 0 )
                    bink_push_audio( b );
            }
        }
        av_packet_unref( b->pkt );
    }
    return sceKernelExitThread( 0 );
}

static void bink_start_worker( binkHandle_t *b ) {
    binkHandle_t *arg = b;
    // any core, one step below the default user priority so it never starves the game thread
    b->thread = sceKernelCreateThread( "bink decode", bink_worker, 0x10000101, 0x40000, 0, 0, NULL );
    if ( b->thread > 0 && sceKernelStartThread( b->thread, sizeof( arg ), &arg ) >= 0 ) {
        b->started = 1;
        return;
    }
    BLOG( "decode thread failed (0x%08X)", (unsigned)b->thread );
    if ( b->thread > 0 ) sceKernelDeleteThread( b->thread );
    b->thread = 0;
    b->eof = 1;
}

#ifdef EFSP_VITA
// hardware MP4 replacements (sp/vita_movie.c)
int  VitaMovie_Open( int handle, const char *name, int *outW, int *outH );
int  VitaMovie_Owns( int handle );
int  VitaMovie_Update( int handle, int silent, unsigned char **outBuf );
void VitaMovie_Restart( int handle );
void VitaMovie_Stop( int handle );
#endif

int Bink_Open( int handle, const char *name, int *outW, int *outH ) {
    binkHandle_t *b;
    char lo[MAX_QPATH];
    int mode, n;
    if ( handle < 0 || handle >= MAX_BINK_HANDLES ) return 0;
    b = &g_bink[handle];
    if ( b->inUse ) bink_free( b );
    memset( b, 0, sizeof( *b ) );

    // vita_video: 0 = no cutscenes, 1 = original Bink from the pak (default),
    // 2 = converted MP4 in hardware when present, else Bink
    Cvar_Get( "vita_video", "1", 0x0001 /* CVAR_ARCHIVE */ );
    Cvar_Get( "vita_videolo", "0", 0x0001 );
    // one-time switch for configs saved by 1.0 (default was 2 = converted MP4): the original
    // videos are the default since the decoder runs on its own core
    if ( Cvar_VariableIntegerValue( "vita_videoDefaults" ) < 1 ) {
        Cvar_Set( "vita_video", "1" );
        Cvar_Get( "vita_videoDefaults", "0", 0x0001 );
        Cvar_Set( "vita_videoDefaults", "1" );
    }
    mode = Cvar_VariableIntegerValue( "vita_video" );
#ifdef EFSP_VITA
    VitaMovie_Stop( handle );
#endif
    if ( mode <= 0 ) {
        BLOG( "cutscene skipped (vita_video 0): %s", name );
        return 0;
    }
#ifdef EFSP_VITA
    if ( mode >= 2 && VitaMovie_Open( handle, name, outW, outH ) )
        return 1;   // a converted MP4 exists: hardware playback
#endif
    // vita_videolo 1: prefer the retail low-resolution variant (video/foo_lo.bik)
    n = (int)strlen( name );
    if ( Cvar_VariableIntegerValue( "vita_videolo" ) && n > 4 && n + 3 < (int)sizeof( lo ) &&
         !Q_stricmp( name + n - 4, ".bik" ) && !strstr( name, "_lo." ) ) {
        char p[MAX_OSPATH];
        long o, l;
        memcpy( lo, name, n - 4 );
        memcpy( lo + n - 4, "_lo.bik", 8 );
        if ( FS_VitaFileRange( lo, p, sizeof( p ), &o, &l ) || FS_ReadFile( lo, NULL ) > 0 )
            name = lo;
    }
    Q_strncpyz( b->name, name, sizeof( b->name ) );
    if ( !bink_setup( b, name ) ) { bink_free( b ); return 0; }
    b->inUse = qtrue;
    if ( outW ) *outW = b->dstW;
    if ( outH ) *outH = b->dstH;
    return 1;
}

int Bink_Update( int handle, int startMs, int nowMs, int silent, unsigned char **outBuf ) {
    binkHandle_t *b;
    long target;
    int produced = 0;
    if ( outBuf ) *outBuf = NULL;
    if ( handle < 0 || handle >= MAX_BINK_HANDLES ) return 0;
#ifdef EFSP_VITA
    if ( VitaMovie_Owns( handle ) )
        return VitaMovie_Update( handle, silent, outBuf );
#endif
    b = &g_bink[handle];
    if ( !b->inUse ) return 0;

    if ( !b->started && !b->eof ) {
        b->wantAudio = ( b->adec && !silent );
        b->openMsec = Sys_Milliseconds();
        b->nextLogMsec = b->openMsec + 500;
        bink_start_worker( b );
    }
    // progress log for the first 3 s, and a watchdog: never hang the game on a cutscene
    {
        int now = Sys_Milliseconds();
        if ( b->openMsec && now >= b->nextLogMsec && now - b->openMsec <= 3000 ) {
            BLOG( "%s +%d ms: worker %s, decoded %ld, shown %ld, audio %u/%u",
                b->name, now - b->openMsec, b->workerAlive ? "running" : "NOT RUNNING",
                b->framesDecoded, b->shown, b->aw, b->ar );
            b->nextLogMsec = now + 500;
        }
        if ( b->openMsec && !b->firstFrameMsec && now - b->openMsec > 3000 ) {
            BLOG( "%s: no frame after 3 s (worker %s, decoded %ld) - skipping the video",
                b->name, b->workerAlive ? "running" : "not running", b->framesDecoded );
            bink_stop_worker( b );
            b->eof = 1;
            return 0;
        }
    }

    // audio: keep the mixer's raw stream a cushion ahead of the DMA clock
    if ( b->wantAudio ) {
        if ( !b->audioPrimed ) {
            S_Update();
            s_rawend[0] = s_soundtime;
            b->audioPrimed = 1;
        }
        while ( ( s_rawend[0] - s_soundtime ) < BINK_RAW_CUSHION ) {
            unsigned avail = b->aw - b->ar, start = b->ar % AFIFO_FRAMES, run;
            if ( !avail ) break;
            run = AFIFO_FRAMES - start;
            if ( run > avail ) run = avail;
            if ( run > 4096 ) run = 4096;
            S_RawSamples( 0, (int)run, b->rate, 2, b->channels,
                          (const byte *)( b->afifo + start * b->channels ), 1.0f, -1 );
            __sync_synchronize();
            b->ar += run;
        }
    }

    // video: show the newest decoded frame that is due
    target = (long)( (double)( nowMs - startMs ) * b->fps / 1000.0 );
    if ( target < 0 ) target = 0;
    {
        // slots in [vr, vw) are owned by main until vr moves past them
        unsigned k = b->vr, w = b->vw, last = 0;
        int have = 0;
        while ( k != w && b->slotIndex[k % NUM_SLOTS] <= target ) {
            if ( have ) b->skipped++;      // decoded but already late: not shown
            last = k;
            have = 1;
            k++;
        }
        if ( have ) {
            memcpy( b->rgba, b->slot[last % NUM_SLOTS], (size_t)b->dstW * b->dstH * 4 );
            __sync_synchronize();
            b->vr = last + 1;              // release the shown and skipped slots to the worker
            b->shown++;
            produced = 1;
            if ( !b->firstFrameMsec ) {
                b->firstFrameMsec = Sys_Milliseconds() - b->openMsec + 1;
                BLOG( "%s: first frame after %d ms", b->name, b->firstFrameMsec - 1 );
            }
        }
    }
    if ( produced && outBuf ) *outBuf = b->rgba;

    // end: all frames shown; keep the last one up until the queued audio has played
    if ( b->eof && b->vr == b->vw && b->aw == b->ar ) {
        if ( !b->endMsec ) b->endMsec = Sys_Milliseconds() ? Sys_Milliseconds() : 1;
        if ( b->wantAudio && s_rawend[0] > s_soundtime && Sys_Milliseconds() - b->endMsec < 3000 )
            return 1;
        if ( b->shown + b->skipped > 0 ) {
            BLOG( "end %s: %ld frames shown, %ld skipped, decode avg %.1f ms max %.1f ms",
                b->name, b->shown, b->skipped,
                b->framesDecoded ? b->decUs / 1000.0 / b->framesDecoded : 0.0, b->decMaxUs / 1000.0 );
            b->shown = b->skipped = 0;     // logged; bink_free stays quiet
        }
        return 0;
    }
    return 1;
}

void Bink_Restart( int handle ) {
    binkHandle_t *b;
    if ( handle < 0 || handle >= MAX_BINK_HANDLES ) return;
#ifdef EFSP_VITA
    if ( VitaMovie_Owns( handle ) ) { VitaMovie_Restart( handle ); return; }
#endif
    b = &g_bink[handle];
    if ( !b->inUse ) return;
    bink_stop_worker( b );
    av_seek_frame( b->fmt, b->vstream, 0, AVSEEK_FLAG_BACKWARD );
    if ( b->vdec ) avcodec_flush_buffers( b->vdec );
    if ( b->adec ) avcodec_flush_buffers( b->adec );
    b->framesDecoded = 0;
    b->vw = b->vr = b->aw = b->ar = 0;
    b->eof = 0;
    b->endMsec = 0;
    b->openMsec = b->firstFrameMsec = b->nextLogMsec = 0;
    b->audioPrimed = 0;   // re-prime the raw-audio clock on the next update
}

void Bink_Stop( int handle ) {
    binkHandle_t *b;
    if ( handle < 0 || handle >= MAX_BINK_HANDLES ) return;
#ifdef EFSP_VITA
    VitaMovie_Stop( handle );
#endif
    b = &g_bink[handle];
    if ( b->inUse ) bink_free( b );
}
