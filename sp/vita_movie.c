// vita_movie.c — hardware cutscene playback on PS Vita (sceAvPlayer, H.264 + AAC).
//
// tools/convert_videos.py turns the retail video/*.bik into 960x544 MP4s that live loose in
// <basedir>/baseEF/video/. When the game asks for video/foo.bik and foo.mp4 exists there, the
// Bink_* front end (bink_ff.c) hands the handle to this player: frames are decoded by the
// Vita's video hardware into GPU-mapped memory and shown without any CPU conversion (the
// renderer re-points the cinematic texture at the YUV frame, see RE_StretchRaw), audio goes
// into the engine's raw sample stream exactly like the Bink path.
#include <vitasdk.h>
#include <psp2/avplayer.h>
#include <malloc.h>
#include <string.h>
#include <stdio.h>
#include "../code/qcommon/q_shared.h"
#include "sp_log.h"

#define MLOG(...) SP_LogI( "movie", __VA_ARGS__ )

extern void S_RawSamples( int stream, int samples, int rate, int width, int channels,
                          const byte *data, float volume, int entityNum );
extern void S_Update( void );
extern int  Sys_Milliseconds( void );
extern int  s_soundtime;
extern int  s_paintedtime;
extern int  s_rawend[];

// renderer side (tr_backend.c)
void R_VitaMovieSetFrame( const void *data, int width, int height );
void R_VitaMovieEnd( int client );

#ifndef MOVIE_BASEDIR
#define MOVIE_BASEDIR "ux0:data/voyagersp/baseEF/"
#endif

static SceAvPlayerHandle s_player;
static int  s_handle = -1;          // cinematic handle we are playing for, -1 = none
static int  s_width, s_height;
static int  s_primed;
static int  s_endMsec;             // Sys_Milliseconds when the player reported the end, 0 = playing
static char s_path[256];

// ---- memory: generic from the heap, frames from GPU-mapped CDRAM blocks ----
#define MAX_GPU_BLOCKS 32
static struct { void *ptr; SceUID uid; } s_gpu[MAX_GPU_BLOCKS];

static void *mv_alloc( void *p, uint32_t align, uint32_t size ) { (void)p; return memalign( align, size ); }
static void  mv_free( void *p, void *ptr ) { (void)p; free( ptr ); }

static void *mv_gpu_alloc( void *p, uint32_t align, uint32_t size ) {
	void *base = NULL;
	int i;
	SceUID uid;
	(void)p;
	// vitaGL claims most of CDRAM at init, so fall back to GPU-mappable main memory
	{
		static const struct { SceKernelMemBlockType type; uint32_t align; const char *name; } pools[] = {
			{ SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,          0x40000,  "cdram" },
			{ SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, 0x100000, "phycont" },
			{ SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,         0x1000,   "uncached" },
		};
		uint32_t req = size;
		int k;
		uid = -1;
		for ( k = 0; k < 3 && uid < 0; k++ ) {
			uint32_t a = align > pools[k].align ? align : pools[k].align;
			size = ( req + a - 1 ) & ~( a - 1 );
			uid = sceKernelAllocMemBlock( "movie_frame", pools[k].type, size, NULL );
			if ( uid >= 0 ) MLOG( "frame buffer %u bytes from %s", size, pools[k].name );
		}
		if ( uid < 0 ) {
			MLOG( "frame alloc of %u bytes failed: 0x%08X", req, uid );
			return NULL;
		}
	}
	sceKernelGetMemBlockBase( uid, &base );
	if ( sceGxmMapMemory( base, size, SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE ) < 0 ) {
		sceKernelFreeMemBlock( uid );
		return NULL;
	}
	for ( i = 0; i < MAX_GPU_BLOCKS; i++ ) {
		if ( !s_gpu[i].ptr ) { s_gpu[i].ptr = base; s_gpu[i].uid = uid; break; }
	}
	return base;
}

static void mv_gpu_free( void *p, void *ptr ) {
	int i;
	(void)p;
	for ( i = 0; i < MAX_GPU_BLOCKS; i++ ) {
		if ( s_gpu[i].ptr == ptr ) {
			sceGxmUnmapMemory( ptr );
			sceKernelFreeMemBlock( s_gpu[i].uid );
			s_gpu[i].ptr = NULL;
			return;
		}
	}
}

static void VitaMovie_Close( void ) {
	if ( s_handle >= 0 ) {
		sceAvPlayerStop( s_player );
		sceAvPlayerClose( s_player );
		R_VitaMovieEnd( s_handle );
	}
	s_handle = -1;
	s_player = 0;
}

static int VitaMovie_Start( void ) {
	static int moduleLoaded;
	SceAvPlayerInitData init;

	if ( !moduleLoaded ) {
		sceSysmoduleLoadModule( SCE_SYSMODULE_AVPLAYER );
		moduleLoaded = 1;
	}
	memset( &init, 0, sizeof( init ) );
	init.memoryReplacement.allocate = mv_alloc;
	init.memoryReplacement.deallocate = mv_free;
	init.memoryReplacement.allocateTexture = mv_gpu_alloc;
	init.memoryReplacement.deallocateTexture = mv_gpu_free;
	init.basePriority = 0xA0;
	init.numOutputVideoFrameBuffers = 2;
	init.autoStart = SCE_TRUE;
	init.debugLevel = 0;

	s_player = sceAvPlayerInit( &init );
	// the handle is really a pointer (e.g. 0x9A08xxxx, negative as int); errors are 0x80xxxxxx
	if ( s_player == 0 || ( (uint32_t)s_player >> 24 ) == 0x80 ) {
		MLOG( "sceAvPlayerInit failed: 0x%08X", s_player );
		return 0;
	}
	if ( sceAvPlayerAddSource( s_player, s_path ) < 0 ) {
		MLOG( "sceAvPlayerAddSource(%s) failed", s_path );
		sceAvPlayerClose( s_player );
		s_player = 0;
		return 0;
	}
	s_primed = 0;
	s_endMsec = 0;
	return 1;
}

// video/foo.bik -> <basedir>/baseEF/video/foo.mp4 if present
int VitaMovie_Open( int handle, const char *name, int *outW, int *outH ) {
	char base[MAX_QPATH];
	const char *slash = strrchr( name, '/' );
	SceIoStat st;
	int n;

	Q_strncpyz( base, slash ? slash + 1 : name, sizeof( base ) );
	n = (int)strlen( base );
	if ( n > 4 && !Q_stricmp( base + n - 4, ".bik" ) ) base[n - 4] = 0;
	snprintf( s_path, sizeof( s_path ), MOVIE_BASEDIR "video/%s.mp4", base );
	if ( sceIoGetstat( s_path, &st ) < 0 )
		return 0;

	VitaMovie_Close();
	if ( !VitaMovie_Start() )
		return 0;
	s_handle = handle;
	// the converter always writes 960x544; real size is taken from the first frame
	s_width = 960; s_height = 544;
	if ( outW ) *outW = s_width;
	if ( outH ) *outH = s_height;
	MLOG( "playing %s (hardware H.264)", s_path );
	return 1;
}

int VitaMovie_Owns( int handle ) {
	return s_handle >= 0 && handle == s_handle;
}

// 1 = still playing, 0 = finished. *outBuf gets the newest frame (or NULL if none new).
int VitaMovie_Update( int handle, int silent, unsigned char **outBuf ) {
	SceAvPlayerFrameInfo frame;

	if ( outBuf ) *outBuf = NULL;
	if ( !VitaMovie_Owns( handle ) )
		return 0;

	if ( !sceAvPlayerIsActive( s_player ) ) {
		// The player goes inactive as soon as it has demuxed the end of the file, while up to
		// s_mixahead of its audio is still queued in the raw stream: ending the cinematic now cut
		// the last words/notes off. Keep the last frame up until that audio has been played.
		if ( !s_endMsec ) s_endMsec = Sys_Milliseconds() ? Sys_Milliseconds() : 1;
		if ( !silent && s_primed && s_rawend[0] > s_soundtime && Sys_Milliseconds() - s_endMsec < 3000 )
			return 1;
		return 0;
	}

	// audio: drain everything the player has ready into the raw stream
	if ( !s_primed ) {
		// sceAvPlayer hands audio over in real time, never ahead, while the mixer has already
		// painted s_mixahead past s_soundtime. Start the stream just past the painted point so
		// each chunk arrives in time to be mixed (it used to land behind it -> choppy sound).
		S_Update();
		s_rawend[0] = s_paintedtime + 1024;
		s_primed = 1;
	}
	memset( &frame, 0, sizeof( frame ) );
	while ( sceAvPlayerGetAudioData( s_player, &frame ) ) {
		int ch = frame.details.audio.channelCount ? frame.details.audio.channelCount : 2;
		int samples = (int)( frame.details.audio.size / ( 2 * ch ) );
		if ( !silent && samples > 0 && frame.pData )
			S_RawSamples( 0, samples, (int)frame.details.audio.sampleRate, 2, ch,
				(const byte *)frame.pData, 1.0f, -1 );
		memset( &frame, 0, sizeof( frame ) );
	}

	// video: newest decoded frame, shown straight from GPU memory
	if ( sceAvPlayerGetVideoData( s_player, &frame ) && frame.pData ) {
		s_width = (int)frame.details.video.width;
		s_height = (int)frame.details.video.height;
		R_VitaMovieSetFrame( frame.pData, s_width, s_height );
		if ( outBuf ) *outBuf = frame.pData;
	}
	return 1;
}

void VitaMovie_Restart( int handle ) {
	if ( !VitaMovie_Owns( handle ) ) return;
	sceAvPlayerStop( s_player );
	sceAvPlayerClose( s_player );
	if ( !VitaMovie_Start() ) {
		R_VitaMovieEnd( s_handle );
		s_handle = -1;
	}
}

void VitaMovie_Stop( int handle ) {
	if ( VitaMovie_Owns( handle ) )
		VitaMovie_Close();
}
