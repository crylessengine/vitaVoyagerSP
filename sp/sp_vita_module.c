// sp_vita_module.c — dlopen/dlsym/dlclose stand-in for the SP bridge (PS Vita), see sp_vita_dl.h.
//
// The SP bridge dlclose()s and re-dlopen()s libefgame.so (efgame.mod) on every map (and libefui.so
// on every UI reload) so the module comes back with pristine globals: retail EF1 SP did
// FreeLibrary+LoadLibrary per map and the game code relies on that (it never bulk-resets
// cg/cgs/level and many file-scope statics).
//
// On the Vita the modules are separate files (modules/efgame.mod, modules/efui.mod in the VPK;
// Raven's STEF-licensed code is kept out of the GPL eboot) loaded by sp_vita_loader.c. The
// first open loads the file, runs its static constructors and snapshots its writable data;
// every later open restores that snapshot instead of reloading. Restoring the post-constructor
// image (instead of zeroing .bss) keeps self-referencing empty STL containers (std::map
// headers) valid, and constructors (which register destructors with atexit) run only once.
// Heap blocks allocated by the module and still owned at reload are leaked, just as they would
// be if the module were unloaded without running destructors.
//
// A module file in ux0:data/voyagersp/modules/ overrides the one in the VPK (custom builds of
// the game code, see README).
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "sp_vita_loader.h"
#include "sp_log.h"

typedef struct { uint32_t off, val; } spnz_t;

typedef struct {
	const char   *name;        // name the bridge asks for
	const char   *file;        // module file name
	spld_module_t mod;
	int           loaded;
	uint8_t      *data0, *data1;     // writable initialized data
	uint8_t      *bss0,  *bss1;      // zero-initialized data (post-ctor contents snapshotted sparsely)
	uint8_t      *dataSnap;
	spnz_t       *bssNZ;             // non-zero 32-bit words of .bss at snapshot time
	uint32_t      numBssNZ;
	int           opens;
} spmod_t;

static spmod_t s_mods[2] = {
	{ "libefgame.so", "efgame.mod" },
	{ "libefui.so",   "efui.mod" },
};
static const char *s_err = "";

static int SPDL_Load( spmod_t *m ) {
	char path[128];
	FILE *f;

	snprintf( path, sizeof( path ), "ux0:data/voyagersp/modules/%s", m->file );
	f = fopen( path, "rb" );
	if ( f ) {
		fclose( f );
		SP_LogI( "spdl", "%s: using override %s", m->name, path );
	} else {
		snprintf( path, sizeof( path ), "app0:modules/%s", m->file );
	}
	if ( !spld_load( path, &m->mod ) ) {
		s_err = spld_error();
		return 0;
	}
	m->data0 = m->mod.data + m->mod.rwOffset;
	m->data1 = m->mod.data + m->mod.bssOffset;
	m->bss0  = m->mod.data + m->mod.bssOffset;
	m->bss1  = m->mod.data + m->mod.dataSize;
	m->loaded = 1;
	return 1;
}

static void SPDL_Snapshot( spmod_t *m ) {
	size_t dsz = (size_t)( m->data1 - m->data0 );
	size_t bsz = (size_t)( m->bss1 - m->bss0 );
	uint32_t *w = (uint32_t *)m->bss0;
	size_t nw = bsz / 4, i, n = 0;

	if ( dsz ) {
		m->dataSnap = (uint8_t *)malloc( dsz );
		if ( m->dataSnap ) memcpy( m->dataSnap, m->data0, dsz );
	}
	for ( i = 0; i < nw; i++ ) if ( w[i] ) n++;
	if ( n ) {
		m->bssNZ = (spnz_t *)malloc( n * sizeof( spnz_t ) );
		n = 0;
		if ( m->bssNZ ) {
			for ( i = 0; i < nw; i++ ) if ( w[i] ) { m->bssNZ[n].off = (uint32_t)i; m->bssNZ[n].val = w[i]; n++; }
		}
	}
	m->numBssNZ = (uint32_t)n;
	SP_LogI( "spdl", "%s: snapshot data %u bytes, bss %u bytes (%u live words)",
		m->name, (unsigned)dsz, (unsigned)bsz, (unsigned)n );
}

static void SPDL_Restore( spmod_t *m ) {
	size_t dsz = (size_t)( m->data1 - m->data0 );
	size_t bsz = (size_t)( m->bss1 - m->bss0 );
	uint32_t *w = (uint32_t *)m->bss0, i;

	if ( dsz && m->dataSnap ) memcpy( m->data0, m->dataSnap, dsz );
	if ( bsz ) memset( m->bss0, 0, bsz );
	for ( i = 0; i < m->numBssNZ; i++ ) w[m->bssNZ[i].off] = m->bssNZ[i].val;
}

void *spdl_open( const char *name ) {
	const char *base;
	int i;
	if ( !name ) { s_err = "null module name"; return NULL; }
	base = strrchr( name, '/' );
	base = base ? base + 1 : name;
	for ( i = 0; i < 2; i++ ) {
		spmod_t *m = &s_mods[i];
		if ( strcmp( base, m->name ) ) continue;
		if ( !m->loaded ) {
			if ( !SPDL_Load( m ) ) return NULL;
			SPDL_Snapshot( m );       // first open: constructors just ran
		} else {
			SPDL_Restore( m );        // reopen: back to the pristine image
		}
		m->opens++;
		SP_LogI( "spdl", "%s: open #%d", m->name, m->opens );
		return m;
	}
	s_err = "unknown module";
	return NULL;
}

void *spdl_sym( void *handle, const char *sym ) {
	spmod_t *m = (spmod_t *)handle;
	void *p;
	if ( !m || !sym || !m->loaded ) { s_err = "bad handle"; return NULL; }
	p = spld_sym( &m->mod, sym );
	if ( !p ) s_err = "symbol not exported";
	return p;
}

int spdl_close( void *handle ) {
	(void)handle;   // the module stays loaded; its state is reset on the next open
	return 0;
}

const char *spdl_error( void ) {
	return s_err;
}
