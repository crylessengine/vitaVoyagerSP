/*
psp2_sp_stubs.c - PS Vita implementations/stubs for engine hooks introduced by the
VoyagerSP (EF1 single-player) engine that have no Vita counterpart yet.
*/
#include <vitasdk.h>
#include <stdio.h>
#include "../qcommon/q_shared.h"
#include "../qcommon/qcommon.h"

/* ---- Bink (.bik) cutscenes ----
 * sp/bink_ff.c + the bink-only FFmpeg (tools/build_ffmpeg_bink.sh) builds, but playback hangs
 * on the first video (frames stop at video/eflogo.bik), so it is not linked yet. Until that is
 * fixed, Bink_Open fails and CIN_PlayCinematic returns -1: the game skips the movie. */
#ifndef EFSP_BINK
int  Bink_IsBinkFile( const char *name ) {
	int n = name ? (int)strlen( name ) : 0;
	return n > 4 && !Q_stricmp( name + n - 4, ".bik" );
}
int  Bink_Open( int handle, const char *name, int *outW, int *outH ) {
	(void)handle; (void)outW; (void)outH;
	Com_Printf( "Bink cutscene skipped (decoder disabled on Vita): %s\n", name ? name : "?" );
	return 0;
}
int  Bink_Update( int handle, int startMs, int nowMs, int silent, unsigned char **outBuf ) {
	(void)handle; (void)startMs; (void)nowMs; (void)silent;
	if ( outBuf ) *outBuf = NULL;
	return 0;
}
void Bink_Restart( int handle ) { (void)handle; }
void Bink_Stop( int handle ) { (void)handle; }
#endif

/* ---- Vulkan device-lost recovery (renderervk only) ---- */
qboolean vk_device_lost( void ) { return qfalse; }
void     vk_clear_device_lost( void ) { }
int      vk_device_lost_report( char *out, int outSize ) { if ( outSize > 0 ) out[0] = 0; return 0; }

/* ---- input ---- */
void IN_Rumble( float low, float high, int ms ) { (void)low; (void)high; (void)ms; }
void IN_SyncMousePosition( void ) { }

/* ---- filesystem ---- */
void Sys_Remove( const char *ospath ) { sceIoRemove( ospath ); }
char *Sys_MicrosoftStorePath( void ) { static char empty[1] = { 0 }; return empty; }
