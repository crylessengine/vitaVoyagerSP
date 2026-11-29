// sp_vita_dl.h — PS Vita stand-in for <dlfcn.h> used by the SP bridge.
//
// On Vita the SP game module (efgame) and SP UI module (efui) ship as separate files
// (modules/*.mod, loaded by sp_vita_loader.c; see Makefile MODULE_RULE). dlopen/dlclose/dlsym
// are mapped onto a tiny registry in sp_vita_module.c, which emulates the "fresh module on every dlopen" semantics the
// SP bridge relies on (as the retail Windows game gets from FreeLibrary/LoadLibrary) by restoring each module's writable sections to the snapshot
// taken right after static initialization.
#ifndef SP_VITA_DL_H
#define SP_VITA_DL_H

#ifdef __cplusplus
extern "C" {
#endif

void       *spdl_open( const char *name );
void       *spdl_sym( void *handle, const char *name );
int         spdl_close( void *handle );
const char *spdl_error( void );

#ifdef __cplusplus
}
#endif

#ifndef RTLD_NOW
#define RTLD_NOW    2
#endif
#ifndef RTLD_GLOBAL
#define RTLD_GLOBAL 0x100
#endif

#define dlopen( n, f )  spdl_open( n )
#define dlsym( h, s )   spdl_sym( h, s )
#define dlclose( h )    spdl_close( h )
#define dlerror()       spdl_error()

#endif
