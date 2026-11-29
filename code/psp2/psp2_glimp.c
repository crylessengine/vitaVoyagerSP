/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#include "../renderercommon/tr_common.h"
#include "../sys/sys_local.h"
#include "../client/keycodes.h"

#include <vitasdk.h>
#include <vitaGL.h>

/*
===============
GLimp_Shutdown
===============
*/
void GLimp_Shutdown( void )
{
	ri.IN_Shutdown();
}

/*
===============
GLimp_Minimize

Minimize the game so that user is back at the desktop
===============
*/
void GLimp_Minimize( void )
{
}


/*
===============
GLimp_LogComment
===============
*/
extern void log2file(const char *format, ...);
void GLimp_LogComment( char *comment )
{
#ifndef RELEASE
	log2file(comment);
#endif
}

#define R_MODE_FALLBACK 3 // 640 * 480

/*
===============
GLimp_Init

This routine is responsible for initializing the OS specific portions
of OpenGL
===============
*/
uint16_t* indices;
float *gVertexBuffer;
uint8_t *gColorBuffer;
float *gTexCoordBuffer;
float *gVertexBufferPtr;
uint8_t *gColorBufferPtr;
float *gTexCoordBufferPtr;
uint8_t inited = 0;

typedef struct vidmode_s
{
	const char *description;
	int width, height;
	float pixelAspect;		// pixel width / height
} vidmode_t;
extern vidmode_t r_vidModes[];

uint32_t cur_width;

void GLimp_Init( qboolean coreContext)
{
	
	if (r_mode->integer < 0) r_mode->integer = 3;
	
	glConfig.vidWidth = r_vidModes[r_mode->integer].width;
	glConfig.vidHeight = r_vidModes[r_mode->integer].height;
	glConfig.colorBits = 32;
	glConfig.depthBits = 32;
	glConfig.stencilBits = 8;
	glConfig.displayFrequency = 60;
	glConfig.stereoEnabled = qfalse;
	
	glConfig.driverType = GLDRV_ICD;
	glConfig.hardwareType = GLHW_GENERIC;
	glConfig.deviceSupportsGamma = qfalse;
	glConfig.textureCompression = TC_S3TC;
	glConfig.textureEnvAddAvailable = qtrue;
	glConfig.windowAspect = ((float)r_vidModes[r_mode->integer].width) / ((float)r_vidModes[r_mode->integer].height);
	glConfig.isFullscreen = qtrue;
	
	if (!inited){
		// Replace vitaGL's boot splashscreen with an empty one that ends immediately: the default
		// one keeps drawing over the first seconds of the game and hid the intro Bink video.
		{
			extern GLboolean GLimp_SplashNone(const vglSplashDetails *details);
			vglSetupCustomSplashscreen(GLimp_SplashNone, GLimp_SplashNone, GLimp_SplashNone, GL_TRUE);
		}
		// vita_msaa 4/2/0: multisampling level (GPU cost). Applied at startup only.
		{
			cvar_t *msaa = Cvar_Get("vita_msaa", "4", CVAR_ARCHIVE | CVAR_LATCH);
			SceGxmMultisampleMode mode = msaa->integer >= 4 ? SCE_GXM_MULTISAMPLE_4X :
				msaa->integer >= 2 ? SCE_GXM_MULTISAMPLE_2X : SCE_GXM_MULTISAMPLE_NONE;
			vglInitExtended(0, glConfig.vidWidth, glConfig.vidHeight, 0x1800000, mode);
		}
		inited = 1;
		cur_width = glConfig.vidWidth;
	}else if (glConfig.vidWidth != cur_width){ // Changed resolution in game, restarting the game
		sceAppMgrLoadExec("app0:/eboot.bin", NULL, NULL);
	}
	int i;
	indices = (uint16_t*)malloc(sizeof(uint16_t)*MAX_INDICES);
	for (i=0;i<MAX_INDICES;i++){
		indices[i] = i;
	}
	vglIndexPointerMapped(indices);
	glEnableClientState(GL_VERTEX_ARRAY);
	gVertexBufferPtr = (float*)malloc(0x100000);
	gColorBufferPtr = (uint8_t*)malloc(0x100000);
	gTexCoordBufferPtr = (float*)malloc(0x100000);
	gVertexBuffer = gVertexBufferPtr;
	gColorBuffer = gColorBufferPtr;
	gTexCoordBuffer = gTexCoordBufferPtr;
	
	strncpy(glConfig.vendor_string, glGetString(GL_VENDOR), sizeof(glConfig.vendor_string));
	strncpy(glConfig.renderer_string, glGetString(GL_RENDERER), sizeof(glConfig.renderer_string));
	strncpy(glConfig.version_string, glGetString(GL_VERSION), sizeof(glConfig.version_string));
	strncpy(glConfig.extensions_string, glGetString(GL_EXTENSIONS), sizeof(glConfig.extensions_string));
	
	qglClearColor( 0, 0, 0, 1 );
	qglClear( GL_COLOR_BUFFER_BIT );
	
}


/*
===============
GLimp_EndFrame

Responsible for doing a swapbuffers
===============
*/
extern uint8_t is_ime_up;

static uint16_t title[SCE_IME_DIALOG_MAX_TITLE_LENGTH];
static uint16_t initial_text[SCE_IME_DIALOG_MAX_TEXT_LENGTH];
static uint16_t input_text[SCE_IME_DIALOG_MAX_TEXT_LENGTH + 1];
char title_keyboard[256];

void ascii2utf(uint16_t* dst, char* src){
	if(!src || !dst)return;
	while(*src)*(dst++)=(*src++);
	*dst=0x00;
}

void utf2ascii(char* dst, uint16_t* src){
	if(!src || !dst)return;
	while(*src)*(dst++)=(*(src++))&0xFF;
	*dst=0x00;
}

void GLimp_EndFrame( void )
{
	switch (is_ime_up) {
	case 1: // New IME request
		{
			memset(input_text, 0, (SCE_IME_DIALOG_MAX_TEXT_LENGTH + 1) << 1);
			memset(initial_text, 0, (SCE_IME_DIALOG_MAX_TEXT_LENGTH) << 1);
			sprintf(title_keyboard, "Keyboard Input");
			ascii2utf(title, title_keyboard);
			SceImeDialogParam param;
			sceImeDialogParamInit(&param);
			param.supportedLanguages = 0x0001FFFF;
			param.languagesForced = SCE_TRUE;
			param.type = SCE_IME_TYPE_BASIC_LATIN;
			param.title = title;
			param.maxTextLength = SCE_IME_DIALOG_MAX_TEXT_LENGTH;
			param.initialText = initial_text;
			param.inputTextBuffer = input_text;
			sceImeDialogInit(&param);
			is_ime_up = 2;
			vglSwapBuffers(GL_TRUE);
		}
		break;
	case 2: // IME running
		{
			SceCommonDialogStatus status = sceImeDialogGetStatus();
			if (status == SCE_COMMON_DIALOG_STATUS_FINISHED) {
				SceImeDialogResult result;
				memset(&result, 0, sizeof(SceImeDialogResult));
				sceImeDialogGetResult(&result);
				if (result.button == SCE_IME_DIALOG_BUTTON_ENTER) {
					utf2ascii(title_keyboard, input_text);
				} else {
					title_keyboard[0] = 0;
				}
				sceImeDialogTerm();
				is_ime_up = 0;
			}
			vglSwapBuffers(GL_TRUE);
		}
		break;
	default:
		{
			// perf overlay: time the frame spends blocked on the GPU/display (psp2_perf.c)
			extern uint64_t psp2_swapWaitUs;
			uint64_t t0 = sceKernelGetProcessTimeWide();
			vglSwapBuffers(GL_FALSE);
			psp2_swapWaitUs += sceKernelGetProcessTimeWide() - t0;
			{ extern void PERF_FrameLimit( void ); PERF_FrameLimit(); }   // vita_fpslock
		}
		break;
	}
	vglIndexPointerMapped(indices);
	gVertexBuffer = gVertexBufferPtr;
	gColorBuffer = gColorBufferPtr;
	gTexCoordBuffer = gTexCoordBufferPtr;
}

/*
===========================================================
SMP acceleration
===========================================================
*/

SceUID renderCommandsEvent, renderCompletedEvent, renderActiveEvent;
void ( *glimpRenderThread )( void );

/*
The render thread is created once and kept for the whole session. RB_RenderThread returns
when the renderer shuts down (woken with NULL data), e.g. on every vid_restart / save load;
the wrapper then simply calls it again, so it goes back to waiting for the next renderer's
commands. Recreating the thread on each restart failed on hardware after a while (the
2 MB stack could no longer be allocated), silently leaving r_smp off: everything then ran
on the main thread (perf.log: rend -1, main ~95%, 18-22 fps on borg1/voy4).
*/
static int GLimp_RenderThreadWrapper(unsigned int args, void* arg) {
	while ( 1 )
		glimpRenderThread();
	return 0;
}


/*
=======================
GLimp_SpawnRenderThread
=======================
*/
SceUID renderThreadHandle;
qboolean GLimp_SpawnRenderThread( void ( *function )( void ) ) {
	int ret;

	glimpRenderThread = function;
	if ( renderThreadHandle > 0 )
		return qtrue;   // already running, waiting in GLimp_RendererSleep

	renderCommandsEvent = sceKernelCreateSema("renderCommandsEvent", 0, 0, 1, NULL);
	renderCompletedEvent = sceKernelCreateSema("renderCompletedEvent", 0, 0, 1, NULL);
	renderActiveEvent = sceKernelCreateSema("renderActiveEvent", 0, 0, 1, NULL);

	renderThreadHandle = sceKernelCreateThread("Renderer Thread", &GLimp_RenderThreadWrapper, 0x10000100, 0x200000, 0, 0, NULL);
	ret = renderThreadHandle < 0 ? renderThreadHandle : sceKernelStartThread(renderThreadHandle, 0, NULL);
	if ( ret < 0 ) {
		FILE *f = fopen( "ux0:data/voyagersp/efsp.log", "a" );
		if ( f ) { fprintf( f, "[efsp E/smp] render thread start failed: 0x%08X\n", ret ); fclose( f ); }
		if ( renderThreadHandle > 0 ) sceKernelDeleteThread( renderThreadHandle );
		renderThreadHandle = 0;
		return qfalse;
	}

	return qtrue;
}

static volatile void *smpData = NULL;
// 1 while the render thread is executing a batch handed over by GLimp_WakeRenderer
static volatile int smpRenderBusy = 0;

void *GLimp_RendererSleep( void ) {
	//printf("entering RendererSleep\n");
	void  *data;

	int dummy;

	// after this, the front end can exit GLimp_FrontEndSleep
	smpRenderBusy = 0;
	__sync_synchronize();
	sceKernelWaitSema(renderCommandsEvent, 1, NULL);
	
	data = smpData;
	
	sceKernelSignalSema(renderActiveEvent, 1);

	return data;
}


// Block until the render thread has finished the last batch. R_IssuePendingRenderCommands
// relies on this ("issue and wait") before the front end touches GL itself (cinematic uploads,
// shader/image registration); the old empty version let both threads drive vitaGL at once.
void GLimp_FrontEndSleep( void ) {
	while ( smpRenderBusy )
		sceKernelDelayThread( 100 );
	__sync_synchronize();
}


void GLimp_WakeRenderer( void *data ) {
	//printf("entering WakeRenderer\n");
	if ( data )
		smpRenderBusy = 1;
	smpData = data;

	sceKernelSignalSema(renderCommandsEvent, 1);
	sceKernelWaitSema(renderActiveEvent, 1, NULL);
}

// Empty vitaGL splashscreen callback (see GLimp_Init): draw nothing and report "finished"
// (returning GL_FALSE keeps the splash, and its commit-hash overlay, on screen forever).
GLboolean GLimp_SplashNone(const vglSplashDetails *details) {
	(void)details;
	return GL_TRUE;
}

// Exported through refimport_t by the newer engine; vitaGL renderergl1 never calls it
// (its render thread exits when woken with NULL data during R_SyncRenderThread/shutdown).
void GLimp_ShutdownRenderThread( void ) {
}

