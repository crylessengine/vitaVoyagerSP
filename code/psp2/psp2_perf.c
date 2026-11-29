/*
psp2_perf.c - on-screen performance overlay for the PS Vita build.

Toggle: hold SELECT and press TRIANGLE (psp2_input.c), or "vita_perf 0/1" in the console.
Shows FPS / frame time, per-thread CPU load (main, renderer, audio) from each thread's
runClocks counter, time spent blocked in vglSwapBuffers ("GPU wait": the frame waited for
the GPU / display - a high value means GPU-bound), ARM/GPU clocks and free memory.

SELECT+SQUARE toggles the 30 fps lock (vita_fpslock), SELECT+CIRCLE the perf log
(vita_perflog -> ux0:data/voyagersp/perf.log).

There is no public user-mode API on the Vita for true GPU utilisation, so the GPU line is
the swap-wait share of the frame plus the GPU clock.
*/
#include <vitasdk.h>
#include <vitaGL.h>
#include <malloc.h>
#include "../client/client.h"
#include "psp2_vstat.h"
#include "vita_version.h"      // VITA_BUILD (Makefile)

extern SceUID renderThreadHandle;   // psp2_glimp.c (only valid when r_smp spawned it)
SceUID psp2_audioThread;            // set by psp2_snd.c
extern int _newlib_heap_size_user;  // sys_main.c

static cvar_t *vita_perf;

// accumulated by GLimp_EndFrame around vglSwapBuffers
uint64_t psp2_swapWaitUs;

typedef struct {
	SceUID uid;
	SceKernelSysClock lastRun;
	float pct;
} perfThread_t;

static perfThread_t pt_main, pt_render, pt_audio;
static uint64_t     lastSampleUs, lastSwapUs;
static int          frames, lastFrameUs;
static float        fps, frameMs, frameMsMax, swapPct;
static float        frameMsMaxAcc;
#define PERF_LINES 9
static char         lines[PERF_LINES][64];

static cvar_t *vita_fpslock;

/*
Perf log (vita_perflog 1, SELECT+CIRCLE): every overlay sample (twice a second) is appended
to ux0:data/voyagersp/perf.log, plus the level-load timing lines. Runs with the overlay
hidden too, so numbers can be collected while playing normally.
*/
#define PERF_LOG_PATH "ux0:data/voyagersp/perf.log"
static cvar_t *vita_perflog;
static FILE   *perfLogFile;
static int     perfLogOn;      // state the file was opened for

static void PERF_LogSync( void ) {
	int want = vita_perflog && vita_perflog->integer;
	if ( want == perfLogOn ) return;
	perfLogOn = want;
	if ( want ) {
		perfLogFile = fopen( PERF_LOG_PATH, "a" );
		if ( perfLogFile ) {
			fprintf( perfLogFile, "# log start v" PRODUCT_VERSION " " VITA_BUILD " t=%.1fs  fields: t fps avgms maxms main%% rend%% audio%% gpuwait%% "
				"armMHz gpuMHz heapMB vramMB lock\n", sceKernelGetProcessTimeWide() / 1e6 );
			fflush( perfLogFile );
		}
	} else if ( perfLogFile ) {
		fprintf( perfLogFile, "# log stop t=%.1fs\n", sceKernelGetProcessTimeWide() / 1e6 );
		fclose( perfLogFile );
		perfLogFile = NULL;
	}
}

static void PERF_LogLine( const char *line ) {
	PERF_LogSync();
	if ( !perfLogFile ) return;
	fprintf( perfLogFile, "%s\n", line );
	fflush( perfLogFile );
}

/*
Level-load profiling: the image loader, sound loader and filesystem add their time here
and the SP bridge brackets each map load with Vita_LoadStatsBegin/Report, which writes
one line to efsp.log.
*/
uint64_t vstat_imgDecodeUs, vstat_imgUploadUs, vstat_sndUs, vstat_fsUs, vstat_fsBytes;
int      vstat_imgCount, vstat_sndCount, vstat_fsCount;
static uint64_t vstat_begin;

uint64_t vstat_us[VS_MAX], vstat_bytes[VS_MAX];
uint32_t vstat_n[VS_MAX];

uint64_t Vita_Now( void ) { return sceKernelGetProcessTimeWide(); }

void Vita_LoadStatsBegin( void ) {
	vstat_imgDecodeUs = vstat_imgUploadUs = vstat_sndUs = vstat_fsUs = vstat_fsBytes = 0;
	vstat_imgCount = vstat_sndCount = vstat_fsCount = 0;
	memset( vstat_us, 0, sizeof( vstat_us ) );
	memset( vstat_bytes, 0, sizeof( vstat_bytes ) );
	memset( vstat_n, 0, sizeof( vstat_n ) );
	vstat_begin = Vita_Now();
}

static void Vita_LoadStatsDetail( char *out, int size ) {
#define VS_S( id ) ( vstat_us[id] / 1e6 )
	Com_sprintf( out, size,
		"load detail: pk3 read %u calls %.1f MB %.1fs, seek %u %.1fs, fopen %u %.1fs, unz %.1fs | "
		"wav %u %.1fs, mp3 %u %.1fs (decode %.1fs) | jpg %u %.1fs, tga %u %.1fs, other %u %.1fs | "
		"models %u %.1fs, world %.1fs, cm %.1fs",
		vstat_n[VS_IORD], vstat_bytes[VS_IORD] / 1048576.0, VS_S( VS_IORD ),
		vstat_n[VS_IOSEEK], VS_S( VS_IOSEEK ), vstat_n[VS_FOPEN], VS_S( VS_FOPEN ), VS_S( VS_UNZ ),
		vstat_n[VS_WAV], VS_S( VS_WAV ), vstat_n[VS_MP3], VS_S( VS_MP3 ), VS_S( VS_MP3DEC ),
		vstat_n[VS_JPG], VS_S( VS_JPG ), vstat_n[VS_TGA], VS_S( VS_TGA ), vstat_n[VS_IMGOTHER], VS_S( VS_IMGOTHER ),
		vstat_n[VS_MODEL], VS_S( VS_MODEL ), VS_S( VS_WORLD ), VS_S( VS_CM ) );
#undef VS_S
}

void Vita_LoadStatsReport( const char *tag ) {
	FILE *f;
	uint64_t total = vstat_begin ? Vita_Now() - vstat_begin : 0;
	char line[512];
	Com_sprintf( line, sizeof( line ),
		"load %s: total %.1fs | images %d decode %.1fs upload %.1fs | sounds %d %.1fs | "
		"file reads %d (%.1f MB) %.1fs",
		tag, total / 1e6, vstat_imgCount, vstat_imgDecodeUs / 1e6, vstat_imgUploadUs / 1e6,
		vstat_sndCount, vstat_sndUs / 1e6, vstat_fsCount, vstat_fsBytes / 1048576.0, vstat_fsUs / 1e6 );
	Com_Printf( "%s\n", line );
	f = fopen( "ux0:data/voyagersp/efsp.log", "a" );
	if ( f ) fprintf( f, "[efsp I/perf] %s\n", line );
	PERF_LogLine( line );
	Vita_LoadStatsDetail( line, sizeof( line ) );
	Com_Printf( "%s\n", line );
	if ( f ) { fprintf( f, "[efsp I/perf] %s\n", line ); fclose( f ); }
	PERF_LogLine( line );
	vstat_begin = 0;
}

void PERF_Init( void ) {
	vita_perf    = Cvar_Get( "vita_perf", "0", CVAR_ARCHIVE );
	vita_fpslock = Cvar_Get( "vita_fpslock", "30", CVAR_ARCHIVE );
	// perf log always starts off (configs from earlier builds saved it with seta)
	vita_perflog = Cvar_Get( "vita_perflog", "0", 0 );
	vita_perflog->flags &= ~CVAR_ARCHIVE;
	Cvar_Set( "vita_perflog", "0" );
	// one-time switch for configs saved by older builds: 30 fps lock on, overlay hidden
	if ( Cvar_VariableIntegerValue( "vita_perfDefaults" ) < 1 ) {
		Cvar_Set( "vita_perf", "0" );
		Cvar_Set( "vita_fpslock", "30" );
		Cvar_Get( "vita_perfDefaults", "0", CVAR_ARCHIVE );
		Cvar_Set( "vita_perfDefaults", "1" );
	}
	pt_main.uid = sceKernelGetThreadId();
	{
		FILE *f = fopen( "ux0:data/voyagersp/efsp.log", "a" );
		if ( f ) { fprintf( f, "[efsp I/build] vitaVoyagerSP v" PRODUCT_VERSION " " VITA_BUILD "\n" ); fclose( f ); }
	}
}

void PERF_Toggle( void ) {
	if ( !vita_perf ) return;
	Cvar_Set( "vita_perf", vita_perf->integer ? "0" : "1" );
}

// SELECT+SQUARE: 30 FPS lock on/off
void PERF_ToggleLock( void ) {
	if ( !vita_fpslock ) return;
	Cvar_Set( "vita_fpslock", vita_fpslock->integer ? "0" : "30" );
}

// SELECT+CIRCLE: perf.log on/off
void PERF_ToggleLog( void ) {
	if ( !vita_perflog ) return;
	Cvar_Set( "vita_perflog", vita_perflog->integer ? "0" : "1" );
	PERF_LogSync();
	// refresh the overlay line now rather than at the next sample
	Com_sprintf( lines[7], sizeof( lines[7] ), "LOG %s  (Sel+Ci)", vita_perflog->integer ? "ON " : "off" );
}

/*
Called by GLimp_EndFrame right after vglSwapBuffers. With vita_fpslock 30, hold each frame
to at least 33.3 ms, then wait for the next vblank so frames stay evenly paced on the 60 Hz
panel (every second refresh) instead of jittering between 16 and 33 ms.
*/
void PERF_FrameLimit( void ) {
	static uint64_t lastFrame;
	uint64_t now, target;
	int fps;

	if ( !vita_fpslock || vita_fpslock->integer <= 0 ) { lastFrame = 0; return; }
	fps = vita_fpslock->integer;
	if ( fps > 60 ) fps = 60;

	now = sceKernelGetProcessTimeWide();
	if ( lastFrame ) {
		target = lastFrame + 1000000 / fps;
		if ( now + 2000 < target ) {          // sleep most of the remainder...
			sceKernelDelayThread( (SceUInt)( target - now - 2000 ) );
		}
		if ( sceKernelGetProcessTimeWide() < target )
			sceDisplayWaitVblankStart();       // ...then snap to the refresh
	}
	lastFrame = sceKernelGetProcessTimeWide();
}

static void PERF_SampleThread( perfThread_t *t, uint64_t dtUs ) {
	SceKernelThreadInfo info;
	if ( t->uid <= 0 ) { t->pct = -1.0f; return; }
	memset( &info, 0, sizeof( info ) );
	info.size = sizeof( info );
	if ( sceKernelGetThreadInfo( t->uid, &info ) < 0 ) { t->pct = -1.0f; return; }
	if ( t->lastRun && dtUs )
		t->pct = 100.0f * (float)( info.runClocks - t->lastRun ) / (float)dtUs;
	t->lastRun = info.runClocks;
}

static void PERF_Sample( void ) {
	uint64_t now = sceKernelGetProcessTimeWide();
	int      nowUs = (int)now;
	uint64_t dt;
	struct mallinfo mi;
	size_t   vfree, vtotal;

	// per-frame stats
	if ( lastFrameUs ) {
		float ms = (float)( nowUs - lastFrameUs ) / 1000.0f;
		if ( ms > frameMsMaxAcc ) frameMsMaxAcc = ms;
	}
	lastFrameUs = nowUs;
	frames++;

	dt = now - lastSampleUs;
	if ( lastSampleUs && dt < 500000 )
		return;   // refresh the numbers twice a second

	if ( lastSampleUs ) {
		fps        = frames * 1000000.0f / (float)dt;
		frameMs    = frames ? ( (float)dt / 1000.0f ) / frames : 0.0f;
		frameMsMax = frameMsMaxAcc;
		swapPct    = 100.0f * (float)( psp2_swapWaitUs - lastSwapUs ) / (float)dt;
		pt_render.uid = renderThreadHandle;
		pt_audio.uid  = psp2_audioThread;
		PERF_SampleThread( &pt_main, dt );
		PERF_SampleThread( &pt_render, dt );
		PERF_SampleThread( &pt_audio, dt );
	} else {
		PERF_SampleThread( &pt_main, 0 );
	}
	lastSampleUs  = now;
	lastSwapUs    = psp2_swapWaitUs;
	frames        = 0;
	frameMsMaxAcc = 0.0f;

	mi = mallinfo();
	// CDRAM pool only (VGL_MEM_ALL mixes pools differently in Free/Total)
	vfree  = vglMemFree( VGL_MEM_VRAM );
	vtotal = vglMemTotal( VGL_MEM_VRAM );

	Com_sprintf( lines[0], sizeof( lines[0] ), "FPS %5.1f  %5.1f ms (max %5.1f)", fps, frameMs, frameMsMax );
	Com_sprintf( lines[1], sizeof( lines[1] ), "CPU main %3.0f%%  %d MHz", pt_main.pct, scePowerGetArmClockFrequency() );
	if ( pt_render.pct >= 0.0f )
		Com_sprintf( lines[2], sizeof( lines[2] ), "CPU rend %3.0f%%  audio %3.0f%%", pt_render.pct, pt_audio.pct );
	else
		Com_sprintf( lines[2], sizeof( lines[2] ), "CPU rend  off  audio %3.0f%%", pt_audio.pct );
	Com_sprintf( lines[3], sizeof( lines[3] ), "GPU wait %3.0f%%  %d MHz", swapPct, scePowerGetGpuClockFrequency() );
	Com_sprintf( lines[4], sizeof( lines[4] ), "RAM heap %4u/%u MB",
		(unsigned)( mi.uordblks >> 20 ), (unsigned)( _newlib_heap_size_user >> 20 ) );
	if ( vfree <= vtotal )
		Com_sprintf( lines[5], sizeof( lines[5] ), "VRAM %4u/%u MB used",
			(unsigned)( ( vtotal - vfree ) >> 20 ), (unsigned)( vtotal >> 20 ) );
	else   // emulators report bogus free sizes
		Com_sprintf( lines[5], sizeof( lines[5] ), "VRAM  n/a /%u MB", (unsigned)( vtotal >> 20 ) );
	if ( vita_fpslock->integer > 0 )
		Com_sprintf( lines[6], sizeof( lines[6] ), "LOCK %d fps ON  (Sel+Sq)", vita_fpslock->integer );
	else
		Com_sprintf( lines[6], sizeof( lines[6] ), "LOCK 30 fps off (Sel+Sq)" );
	Com_sprintf( lines[7], sizeof( lines[7] ), "LOG %s  (Sel+Ci)", vita_perflog->integer ? "ON " : "off" );
	Com_sprintf( lines[8], sizeof( lines[8] ), "v%s %s", PRODUCT_VERSION, VITA_BUILD );

	PERF_LogSync();
	if ( perfLogFile && fps > 0.0f ) {
		char row[160];
		Com_sprintf( row, sizeof( row ), "%.1f %.1f %.1f %.1f %.0f %.0f %.0f %.0f %d %d %u %d %d",
			now / 1e6, fps, frameMs, frameMsMax, pt_main.pct, pt_render.pct, pt_audio.pct, swapPct,
			scePowerGetArmClockFrequency(), scePowerGetGpuClockFrequency(),
			(unsigned)( mi.uordblks >> 20 ),
			vfree <= vtotal ? (int)( ( vtotal - vfree ) >> 20 ) : -1,
			vita_fpslock->integer );
		PERF_LogLine( row );
	}
}

// Called from SCR_UpdateScreen after the frame's 2D/3D is issued, before re.EndFrame.
void PERF_Draw( void ) {
	static vec4_t bg = { 0.0f, 0.0f, 0.0f, 0.55f };
	static vec4_t fg = { 1.0f, 0.8f, 0.2f, 1.0f };
	int i, x = 4, y = 4;

	if ( !vita_perf ) return;
	if ( vita_perf->integer || vita_perflog->integer || perfLogOn )
		PERF_Sample();      // logging samples even with the overlay hidden
	else
		lastSampleUs = lastFrameUs = 0;   // restart cleanly when turned back on
	if ( !vita_perf->integer )
		return;

	// SCR_FillRect works in the 640x480 virtual screen; small chars are drawn in real pixels.
	SCR_FillRect( 0, 0, ( 32 * SMALLCHAR_WIDTH + 8 ) * 640.0f / cls.glconfig.vidWidth,
		( PERF_LINES * SMALLCHAR_HEIGHT + 8 ) * 480.0f / cls.glconfig.vidHeight, bg );
	for ( i = 0; i < PERF_LINES; i++ )
		SCR_DrawSmallStringExt( x, y + i * SMALLCHAR_HEIGHT, lines[i], fg, qtrue, qtrue );
	re.SetColor( NULL );
}
