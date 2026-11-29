// sp_vita_loader.h - runtime loader for the separately shipped SP game modules (PS Vita).
// See sp_vita_loader.c.
#ifndef SP_VITA_LOADER_H
#define SP_VITA_LOADER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
	const char *name;
	void       *addr;
} spld_export_t;

typedef struct {
	uint8_t       *code;        // executable block (text, unwind tables, stubs)
	uint32_t       codeSize;
	uint8_t       *data;        // heap block: [0, rwOffset) read-only, [rwOffset, bssOffset) data, [bssOffset, dataSize) bss
	uint32_t       dataSize;
	uint32_t       rwOffset;
	uint32_t       bssOffset;
	spld_export_t *exports;
	uint32_t       numExports;
} spld_module_t;

int         spld_load( const char *path, spld_module_t *mod );   // 1 on success
void       *spld_sym( const spld_module_t *mod, const char *name );
const char *spld_error( void );

#ifdef __cplusplus
}
#endif

#endif
