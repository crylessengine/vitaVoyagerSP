// psp2_vstat.h - detailed level-load profiling counters (PS Vita), reported by
// Vita_LoadStatsReport (psp2_perf.c) as a "load detail" line in efsp.log / perf.log.
#ifndef PSP2_VSTAT_H
#define PSP2_VSTAT_H

#include <stdint.h>

enum {
	VS_IORD,      // fread on pk3 archives (raw card reads through stdio)
	VS_IOSEEK,    // fseek on pk3 archives
	VS_FOPEN,     // FS_FOpenFileRead calls (incl. failed lookups)
	VS_UNZ,       // unzReadCurrentFile (inflate + its reads)
	VS_WAV,       // WAV sound loads
	VS_MP3,       // MP3 sound loads (scan + decode + reads)
	VS_MP3DEC,    // libmad frame decode + synth inside MP3 loads
	VS_JPG,       // JPEG decode (incl. file read)
	VS_TGA,       // TGA decode (incl. file read)
	VS_IMGOTHER,  // other image formats
	VS_MODEL,     // RE_RegisterModel
	VS_WORLD,     // RE_LoadWorldMap
	VS_CM,        // CM_LoadMap (collision)
	VS_MAX
};

extern uint64_t vstat_us[VS_MAX];
extern uint64_t vstat_bytes[VS_MAX];
extern uint32_t vstat_n[VS_MAX];
uint64_t Vita_Now( void );

#define VSTAT_BEGIN()        uint64_t vstat_t0_ = Vita_Now()
#define VSTAT_END( id, b )   do { vstat_us[id] += Vita_Now() - vstat_t0_; vstat_bytes[id] += (b); vstat_n[id]++; } while ( 0 )

#endif
