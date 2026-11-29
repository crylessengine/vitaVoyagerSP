/*
sp_vita_loader.c - minimal runtime loader for the SP game modules (PS Vita).

The SP game (efgame) and UI (efui) modules are built from Raven's Elite Force SP source,
which is under the STEF Game Source License, not the GPL. They are therefore NOT linked
into the GPL engine (eboot.bin); they ship as separate files and are loaded here at run
time, the same arrangement as the retail Windows game (efgamex86.dll). On the Vita the module
files are efgame.mod / efui.mod (registry keys "libefgame.so" / "libefui.so"). The engine and modules talk only through the GetGameAPI/GetUIAPI tables.

Each module file is a stripped, partially linked ARM ELF relocatable object (ET_REL,
"ld -r" output, Makefile MODULE_RULE). Loading:
  - executable sections and their unwind tables go into a code block from
    sceKernelAllocMemBlockForVM (the same mechanism the QVM JIT uses); everything else
    (rodata, data, bss, init_array) goes into one heap block, writable sections last;
  - undefined symbols (only C/C++ runtime: libc, libm, libstdc++, libgcc, pthread) are
    resolved against spmod_symtab, a name->address table generated at build time from
    the modules' undefined symbols (build/obj/spmod_syms.S);
  - calls into the eboot go through 8-byte stubs in the code block, so the Thumb BL range
    (+-16 MB) never matters;
  - relocations: R_ARM_ABS32, TARGET1, REL32, PREL31, THM_CALL, THM_JUMP24,
    THM_MOVW_ABS_NC, THM_MOVT_ABS (all this toolchain emits for the modules);
  - .init_array constructors are run once after relocation.

This file is part of the engine (GPLv2 or later).
*/
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <malloc.h>
#include <psp2/kernel/sysmem.h>
#include "sp_vita_loader.h"
#include "sp_log.h"

// ---- ELF32 definitions (newlib has no <elf.h>) ----
typedef struct {
	unsigned char e_ident[16];
	uint16_t e_type, e_machine;
	uint32_t e_version, e_entry, e_phoff, e_shoff, e_flags;
	uint16_t e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx;
} elf_ehdr_t;

typedef struct {
	uint32_t sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link, sh_info, sh_addralign, sh_entsize;
} elf_shdr_t;

typedef struct {
	uint32_t st_name, st_value, st_size;
	unsigned char st_info, st_other;
	uint16_t st_shndx;
} elf_sym_t;

typedef struct { uint32_t r_offset, r_info; } elf_rel_t;

#define ET_REL          1
#define EM_ARM          40
#define SHT_SYMTAB      2
#define SHT_RELA        4
#define SHT_NOBITS      8
#define SHT_REL         9
#define SHT_INIT_ARRAY  14
#define SHT_ARM_EXIDX   0x70000001
#define SHF_WRITE       0x1
#define SHF_ALLOC       0x2
#define SHF_EXECINSTR   0x4
#define SHN_UNDEF       0
#define SHN_ABS         0xfff1
#define SHN_COMMON      0xfff2
#define STT_FUNC        2
#define STT_SECTION     3
#define STB_WEAK        2

#define R_ARM_NONE            0
#define R_ARM_ABS32           2
#define R_ARM_REL32           3
#define R_ARM_THM_CALL        10
#define R_ARM_THM_JUMP24      30
#define R_ARM_TARGET1         38
#define R_ARM_V4BX            40
#define R_ARM_PREL31          42
#define R_ARM_THM_MOVW_ABS_NC 47
#define R_ARM_THM_MOVT_ABS    48

// generated: { name, address } pairs, terminated by { NULL, NULL }
typedef struct { const char *name; void *addr; } spmod_symbol_t;
extern const spmod_symbol_t spmod_symtab[];

// ---- code memory: one VM block shared by both modules (they stay loaded) ----
#define CODE_BLOCK_SIZE ( 2 * 1024 * 1024 )
static SceUID   s_codeBlock = -1;
static uint8_t *s_codeBase;
static uint32_t s_codeUsed;

static char s_err[160];

const char *spld_error( void ) { return s_err; }

static int SPLD_Fail( const char *fmt, const char *a, unsigned b ) {
	snprintf( s_err, sizeof( s_err ), fmt, a, b );
	SP_LogE( "spld", "%s", s_err );
	return 0;
}

static uint8_t *SPLD_CodeAlloc( uint32_t size ) {
	uint8_t *p;
	if ( s_codeBlock < 0 ) {
		void *base = NULL;
		s_codeBlock = sceKernelAllocMemBlockForVM( "spmod code", CODE_BLOCK_SIZE );
		if ( s_codeBlock < 0 ) {
			SPLD_Fail( "code block alloc failed: %s0x%08X", "", (unsigned)s_codeBlock );
			return NULL;
		}
		sceKernelGetMemBlockBase( s_codeBlock, &base );
		s_codeBase = (uint8_t *)base;
		sceKernelOpenVMDomain();     // writable until synced (same pattern as vm_armv7l.c)
	}
	s_codeUsed = ( s_codeUsed + 63 ) & ~63u;
	if ( s_codeUsed + size > CODE_BLOCK_SIZE ) {
		SPLD_Fail( "code block full (%s%u bytes needed)", "", size );
		return NULL;
	}
	p = s_codeBase + s_codeUsed;
	s_codeUsed += size;
	return p;
}

static void *SPLD_LookupRuntime( const char *name ) {
	const spmod_symbol_t *s;
	for ( s = spmod_symtab; s->name; s++ )
		if ( !strcmp( s->name, name ) ) return s->addr;
	return NULL;
}

static uint32_t rd32( const uint8_t *p ) { uint32_t v; memcpy( &v, p, 4 ); return v; }
static void     wr32( uint8_t *p, uint32_t v ) { memcpy( p, &v, 4 ); }
static uint16_t rd16( const uint8_t *p ) { uint16_t v; memcpy( &v, p, 2 ); return v; }
static void     wr16( uint8_t *p, uint16_t v ) { memcpy( p, &v, 2 ); }

// Thumb-2 BL/BLX/B.W immediate (T1/T2/T4 share this layout)
static int32_t thm_branch_get( const uint8_t *p ) {
	uint32_t h1 = rd16( p ), h2 = rd16( p + 2 );
	uint32_t s = ( h1 >> 10 ) & 1, j1 = ( h2 >> 13 ) & 1, j2 = ( h2 >> 11 ) & 1;
	uint32_t i1 = !( j1 ^ s ), i2 = !( j2 ^ s );
	uint32_t v = ( s << 24 ) | ( i1 << 23 ) | ( i2 << 22 ) | ( ( h1 & 0x3ff ) << 12 ) | ( ( h2 & 0x7ff ) << 1 );
	return (int32_t)( v << 7 ) >> 7;
}

static int thm_branch_set( uint8_t *p, int32_t off, int blx ) {
	uint32_t h1 = rd16( p ), h2 = rd16( p + 2 );
	uint32_t s, i1, i2, j1, j2;
	if ( off < -( 1 << 24 ) || off >= ( 1 << 24 ) ) return 0;
	s  = ( (uint32_t)off >> 24 ) & 1;
	i1 = ( (uint32_t)off >> 23 ) & 1;
	i2 = ( (uint32_t)off >> 22 ) & 1;
	j1 = ( !i1 ) ^ s;
	j2 = ( !i2 ) ^ s;
	h1 = ( h1 & 0xf800 ) | ( s << 10 ) | ( ( (uint32_t)off >> 12 ) & 0x3ff );
	h2 = ( h2 & 0xd000 ) | ( j1 << 13 ) | ( j2 << 11 ) | ( ( (uint32_t)off >> 1 ) & 0x7ff );
	if ( blx >= 0 ) {                         // BL (bit 12 set) or BLX (clear, H bit 0)
		if ( blx ) h2 &= ~( ( 1u << 12 ) | 1u );
		else       h2 |= ( 1u << 12 );
	}
	wr16( p, (uint16_t)h1 );
	wr16( p + 2, (uint16_t)h2 );
	return 1;
}

static uint32_t thm_mov_get( const uint8_t *p ) {
	uint32_t h1 = rd16( p ), h2 = rd16( p + 2 );
	return ( ( h1 & 0xf ) << 12 ) | ( ( ( h1 >> 10 ) & 1 ) << 11 ) | ( ( ( h2 >> 12 ) & 7 ) << 8 ) | ( h2 & 0xff );
}

static void thm_mov_set( uint8_t *p, uint32_t v ) {
	uint32_t h1 = rd16( p ), h2 = rd16( p + 2 );
	h1 = ( h1 & 0xfbf0 ) | ( ( ( v >> 11 ) & 1 ) << 10 ) | ( ( v >> 12 ) & 0xf );
	h2 = ( h2 & 0x8f00 ) | ( ( ( v >> 8 ) & 7 ) << 12 ) | ( v & 0xff );
	wr16( p, (uint16_t)h1 );
	wr16( p + 2, (uint16_t)h2 );
}

static int SPLD_IsCodeSection( const elf_shdr_t *sh, const char *name ) {
	return ( sh->sh_flags & SHF_EXECINSTR ) || sh->sh_type == SHT_ARM_EXIDX || !strncmp( name, ".ARM.extab", 10 );
}

int spld_load( const char *path, spld_module_t *mod ) {
	FILE *f;
	long fsize;
	uint8_t *file = NULL, *code, *data;
	elf_ehdr_t *eh;
	elf_shdr_t *sh;
	const char *shstr;
	uint32_t i, codeSize = 0, roSize = 0, rwSize = 0, bssSize = 0, numSyms = 0, numStubs = 0;
	uint32_t *secAddr = NULL, *symAddr = NULL, *stubOf = NULL;
	elf_sym_t *syms = NULL;
	const char *strtab = NULL;
	int ok = 0;

	memset( mod, 0, sizeof( *mod ) );

	// ---- read the whole file ----
	f = fopen( path, "rb" );
	if ( !f ) return SPLD_Fail( "cannot open %s%.0u", path, 0 );
	fseek( f, 0, SEEK_END );
	fsize = ftell( f );
	fseek( f, 0, SEEK_SET );
	file = (uint8_t *)malloc( fsize );
	if ( !file || fread( file, 1, fsize, f ) != (size_t)fsize ) {
		fclose( f );
		free( file );
		return SPLD_Fail( "cannot read %s (%u bytes)", path, (unsigned)fsize );
	}
	fclose( f );

	eh = (elf_ehdr_t *)file;
	if ( fsize < (long)sizeof( *eh ) || memcmp( eh->e_ident, "\x7f" "ELF", 4 ) || eh->e_ident[4] != 1 ||
	     eh->e_type != ET_REL || eh->e_machine != EM_ARM || eh->e_shentsize != sizeof( elf_shdr_t ) ) {
		SPLD_Fail( "%s is not an ARM ELF relocatable object%u", path, 0 );
		goto done;
	}
	sh = (elf_shdr_t *)( file + eh->e_shoff );
	shstr = (const char *)file + sh[eh->e_shstrndx].sh_offset;

	secAddr = (uint32_t *)calloc( eh->e_shnum, sizeof( uint32_t ) );
	if ( !secAddr ) goto oom;

	// ---- symbol table (exactly one in a relocatable object) ----
	for ( i = 0; i < eh->e_shnum; i++ ) {
		if ( sh[i].sh_type == SHT_SYMTAB ) {
			syms = (elf_sym_t *)( file + sh[i].sh_offset );
			numSyms = sh[i].sh_size / sizeof( elf_sym_t );
			strtab = (const char *)file + sh[sh[i].sh_link].sh_offset;
		}
		if ( sh[i].sh_type == SHT_RELA ) {
			SPLD_Fail( "%s: RELA relocations are not supported%u", path, 0 );
			goto done;
		}
	}
	if ( !syms ) { SPLD_Fail( "%s: no symbol table%u", path, 0 ); goto done; }
	for ( i = 0; i < numSyms; i++ ) {
		if ( syms[i].st_shndx == SHN_COMMON ) {
			SPLD_Fail( "%s: common symbol %s (link with ld -r -d)", path, 0 );
			goto done;
		}
		if ( syms[i].st_shndx == SHN_UNDEF && syms[i].st_name ) numStubs++;
	}

	// ---- layout: code block (text, unwind tables, stubs) and heap block (ro, rw, bss) ----
#define ALIGN_UP( v, a ) ( ( (v) + ( (a) ? (a) : 1 ) - 1 ) & ~( ( (a) ? (a) : 1 ) - 1 ) )
	for ( i = 0; i < eh->e_shnum; i++ ) {
		const char *name = shstr + sh[i].sh_name;
		uint32_t al = sh[i].sh_addralign > 4 ? sh[i].sh_addralign : 4;
		if ( !( sh[i].sh_flags & SHF_ALLOC ) || !sh[i].sh_size ) continue;
		if ( SPLD_IsCodeSection( &sh[i], name ) ) {
			codeSize = ALIGN_UP( codeSize, al );
			secAddr[i] = codeSize;
			codeSize += sh[i].sh_size;
		} else if ( !( sh[i].sh_flags & SHF_WRITE ) ) {
			roSize = ALIGN_UP( roSize, al );
			secAddr[i] = roSize;
			roSize += sh[i].sh_size;
		}
	}
	// writable sections after read-only data, NOBITS last, so [rw, bss) are contiguous ranges
	rwSize = ALIGN_UP( roSize, 64 );
	mod->rwOffset = rwSize;
	for ( i = 0; i < eh->e_shnum; i++ ) {
		uint32_t al = sh[i].sh_addralign > 4 ? sh[i].sh_addralign : 4;
		if ( !( sh[i].sh_flags & SHF_ALLOC ) || !sh[i].sh_size || !( sh[i].sh_flags & SHF_WRITE ) ) continue;
		if ( SPLD_IsCodeSection( &sh[i], shstr + sh[i].sh_name ) || sh[i].sh_type == SHT_NOBITS ) continue;
		rwSize = ALIGN_UP( rwSize, al );
		secAddr[i] = rwSize;
		rwSize += sh[i].sh_size;
	}
	bssSize = ALIGN_UP( rwSize, 64 );
	mod->bssOffset = bssSize;
	for ( i = 0; i < eh->e_shnum; i++ ) {
		uint32_t al = sh[i].sh_addralign > 4 ? sh[i].sh_addralign : 4;
		if ( !( sh[i].sh_flags & SHF_ALLOC ) || !sh[i].sh_size || sh[i].sh_type != SHT_NOBITS ) continue;
		if ( SPLD_IsCodeSection( &sh[i], shstr + sh[i].sh_name ) ) continue;
		bssSize = ALIGN_UP( bssSize, al );
		secAddr[i] = bssSize;
		bssSize += sh[i].sh_size;
	}
	codeSize = ALIGN_UP( codeSize, 8 );
	mod->codeSize = codeSize + numStubs * 8;

	code = SPLD_CodeAlloc( mod->codeSize );
	if ( !code ) goto done;
	data = (uint8_t *)memalign( 64, bssSize ? bssSize : 64 );
	if ( !data ) goto oom;
	mod->code = code;
	mod->data = data;
	mod->dataSize = bssSize;

	// ---- copy section contents, zero bss ----
	memset( data, 0, bssSize );
	for ( i = 0; i < eh->e_shnum; i++ ) {
		uint8_t *base;
		if ( !( sh[i].sh_flags & SHF_ALLOC ) || !sh[i].sh_size ) continue;
		base = SPLD_IsCodeSection( &sh[i], shstr + sh[i].sh_name ) ? code : data;
		secAddr[i] += (uint32_t)base;
		if ( sh[i].sh_type != SHT_NOBITS )
			memcpy( (void *)secAddr[i], file + sh[i].sh_offset, sh[i].sh_size );
	}

	// ---- resolve symbols; undefined ones get a stub: ldr.w pc, [pc, #0] ; .word target ----
	symAddr = (uint32_t *)calloc( numSyms, sizeof( uint32_t ) );
	stubOf  = (uint32_t *)calloc( numSyms, sizeof( uint32_t ) );
	if ( !symAddr || !stubOf ) goto oom;
	{
		uint8_t *stub = code + codeSize;
		for ( i = 1; i < numSyms; i++ ) {
			const elf_sym_t *s = &syms[i];
			if ( s->st_shndx == SHN_UNDEF ) {
				const char *name = strtab + s->st_name;
				void *a;
				if ( !s->st_name ) continue;
				a = SPLD_LookupRuntime( name );
				if ( !a && ( s->st_info >> 4 ) != STB_WEAK ) {
					SPLD_Fail( "unresolved symbol %s%u", name, 0 );
					goto done;
				}
				symAddr[i] = (uint32_t)a;
				wr16( stub, 0xf8df );
				wr16( stub + 2, 0xf000 );
				wr32( stub + 4, (uint32_t)a );
				stubOf[i] = (uint32_t)stub | 1;
				stub += 8;
			} else if ( s->st_shndx == SHN_ABS ) {
				symAddr[i] = s->st_value;
			} else if ( s->st_shndx < eh->e_shnum ) {
				symAddr[i] = secAddr[s->st_shndx] + s->st_value;   // st_value keeps the Thumb bit
			}
		}
	}

	// ---- apply relocations to allocated sections ----
	for ( i = 0; i < eh->e_shnum; i++ ) {
		const elf_rel_t *rel;
		uint32_t n, k, tgt = sh[i].sh_info;
		if ( sh[i].sh_type != SHT_REL || tgt >= eh->e_shnum || !( sh[tgt].sh_flags & SHF_ALLOC ) ) continue;
		rel = (const elf_rel_t *)( file + sh[i].sh_offset );
		n = sh[i].sh_size / sizeof( elf_rel_t );
		for ( k = 0; k < n; k++ ) {
			uint32_t type = rel[k].r_info & 0xff, si = rel[k].r_info >> 8;
			uint8_t *P = (uint8_t *)( secAddr[tgt] + rel[k].r_offset );
			uint32_t S = si < numSyms ? symAddr[si] : 0;
			int isFunc = si < numSyms && ( syms[si].st_info & 0xf ) == STT_FUNC;
			int undef  = si < numSyms && syms[si].st_shndx == SHN_UNDEF;
			const char *sname = si < numSyms ? strtab + syms[si].st_name : "?";
			switch ( type ) {
			case R_ARM_NONE:
			case R_ARM_V4BX:
				break;
			case R_ARM_ABS32:
			case R_ARM_TARGET1:
				wr32( P, rd32( P ) + S );
				break;
			case R_ARM_REL32:
				wr32( P, rd32( P ) + S - (uint32_t)P );
				break;
			case R_ARM_PREL31: {
				uint32_t T = undef ? stubOf[si] : S;
				int32_t A = (int32_t)( rd32( P ) << 1 ) >> 1;
				int32_t v = (int32_t)( T + A - (uint32_t)P );
				if ( v < -( 1 << 30 ) || v >= ( 1 << 30 ) ) { SPLD_Fail( "PREL31 out of range for %s%u", sname, 0 ); goto done; }
				wr32( P, ( rd32( P ) & 0x80000000u ) | ( (uint32_t)v & 0x7fffffffu ) );
				break;
			}
			case R_ARM_THM_CALL:
			case R_ARM_THM_JUMP24: {
				int32_t A = thm_branch_get( P );
				uint32_t T = undef ? stubOf[si] : S;
				int blx = -1;   // keep the encoded form unless the target's mode is known
				int32_t off;
				if ( type == R_ARM_THM_CALL && ( undef || isFunc ) ) blx = ( T & 1 ) ? 0 : 1;
				if ( blx == 1 ) off = (int32_t)( T + A - ( (uint32_t)P & ~3u ) );
				else if ( type == R_ARM_THM_JUMP24 && isFunc && !undef && !( T & 1 ) ) {
					SPLD_Fail( "B.W to ARM-mode function %s%u", sname, 0 );
					goto done;
				} else off = (int32_t)( ( T & ~1u ) + A - (uint32_t)P );
				if ( !thm_branch_set( P, off, blx ) ) { SPLD_Fail( "branch out of range for %s%u", sname, 0 ); goto done; }
				break;
			}
			case R_ARM_THM_MOVW_ABS_NC:
			case R_ARM_THM_MOVT_ABS: {
				uint32_t X = S + (uint32_t)(int32_t)(int16_t)thm_mov_get( P );
				thm_mov_set( P, type == R_ARM_THM_MOVW_ABS_NC ? ( X & 0xffff ) : ( X >> 16 ) );
				break;
			}
			default:
				SPLD_Fail( "unsupported relocation type %s%u", "", type );
				goto done;
			}
		}
	}

	sceKernelSyncVMDomain( s_codeBlock, code, mod->codeSize );

	// ---- keep the symbol table for spld_sym (only globals are exported) ----
	mod->numExports = 0;
	for ( i = 1; i < numSyms; i++ )
		if ( ( syms[i].st_info >> 4 ) != 0 && syms[i].st_shndx != SHN_UNDEF && syms[i].st_name ) mod->numExports++;
	mod->exports = (spld_export_t *)calloc( mod->numExports ? mod->numExports : 1, sizeof( spld_export_t ) );
	if ( !mod->exports ) goto oom;
	mod->numExports = 0;
	for ( i = 1; i < numSyms; i++ ) {
		if ( ( syms[i].st_info >> 4 ) == 0 || syms[i].st_shndx == SHN_UNDEF || !syms[i].st_name ) continue;
		mod->exports[mod->numExports].name = strdup( strtab + syms[i].st_name );
		mod->exports[mod->numExports].addr = (void *)symAddr[i];
		mod->numExports++;
	}

	// ---- static constructors ----
	for ( i = 0; i < eh->e_shnum; i++ ) {
		if ( sh[i].sh_type == SHT_INIT_ARRAY && ( sh[i].sh_flags & SHF_ALLOC ) ) {
			void ( **fn )( void ) = (void ( ** )( void ))secAddr[i];
			uint32_t n = sh[i].sh_size / 4, k;
			for ( k = 0; k < n; k++ ) if ( fn[k] ) fn[k]();
		}
	}

	SP_LogI( "spld", "%s: code %p+%u (%u stubs), data %p+%u (rw at +%u, bss at +%u), %u exports",
		path, (void *)code, (unsigned)mod->codeSize, (unsigned)numStubs, (void *)data, (unsigned)bssSize,
		(unsigned)mod->rwOffset, (unsigned)mod->bssOffset, (unsigned)mod->numExports );
	ok = 1;
	goto done;

oom:
	SPLD_Fail( "out of memory loading %s%u", path, 0 );
done:
	free( secAddr );
	free( symAddr );
	free( stubOf );
	free( file );
	return ok;
}

void *spld_sym( const spld_module_t *mod, const char *name ) {
	uint32_t i;
	for ( i = 0; i < mod->numExports; i++ )
		if ( !strcmp( mod->exports[i].name, name ) ) return mod->exports[i].addr;
	return NULL;
}
