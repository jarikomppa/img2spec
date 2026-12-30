/*
 *	Copyright (c) 2015-2016 Jari Komppa, http://iki.fi/sol
 *
 *	This software is provided 'as-is', without any express or implied
 *	warranty. In no event will the authors be held liable for any damages
 *	arising from the use of this software.
 *
 *	Permission is granted to anyone to use this software for any purpose,
 *	including commercial applications, and to alter it and redistribute it
 *	freely, subject to the following restrictions:
 *
 *	1. The origin of this software must not be misrepresented; you must not
 *	claim that you wrote the original software. If you use this software
 *	in a product, an acknowledgement in the product documentation would be
 *	appreciated but is not required.
 *	2. Altered source versions must be plainly marked as such, and must not be
 *	misrepresented as being the original software.
 *	3. This notice may not be removed or altered from any source distribution.
 */

/*
Note that this is (largely) a quick hack, so the
code quality leaves a lot to be desired..
Still, if you find it useful, great!
*/

#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS
#define NOMINMAX
#endif

#include <string.h>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#else
#include <sys/stat.h>
#endif
#include "platform/common.h"

#include "imgui.h"
#include "imgui_impl_sdl2.h"
#include "imgui_impl_opengl2.h"
#include "imgui_internal.h"
#include "imgui_user.h"

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <algorithm>
#include <string>
#include <vector>
#include <filesystem>
#include <SDL.h>
#include <SDL_syswm.h>
#include <SDL_opengl.h>

#include "platform/platform.h"
#include "platform/process.h"
#include "core/cli.h"
#include "core/convert.h"

#include "parson/parson.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include "stb_image_resize.h"

#ifndef VERSION
#define VERSION "5.9"
#endif

#define SERIALIZE(x) json_object_dotset_number(root, #x, x);
#define DESERIALIZE(x) if (json_object_dotget_value(root, #x) != NULL) x = json_object_dotget_number(root, #x);


char *gSourceImageName = 0;
unsigned int *gSourceImageData = 0;
int gSourceImageX = 0, gSourceImageY = 0;
int gSourceImageDate = 0;

int float_to_color(float aR, float aG, float aB);
void bitmap_to_float(unsigned int *aBitmap);
void update_texture(GLuint aTexture, unsigned int *aBitmap);

// Do we need to recalculate?
int gDirty = 1;
// Do we need to rescale etc?
int gDirtyPic = 0;


// used to avoid id collisions in ImGui
int gUniqueValueCounter = 0;

bool gWindowZoomedOutput = false;
bool gWindowZoomedInput = false;
bool gWindowZoomedModified = false;
bool gWindowAttribBitmap = false;
bool gWindowHistograms = false;
bool gWindowCellInspector = false;
int gHoverCellX = -1;
int gHoverCellY = -1;
int gHoverView = -1;
bool gWindowOptions = false;
bool gWindowModifierPalette = false;
bool gWindowAbout = false;
bool gWindowHelp = false;
bool gOptShowOriginal = true;
bool gOptShowModified = true;
bool gOptShowResult = true;
int gOptPreviewMode = 0; // 0 All, 1 Original, 2 Modified, 3 Result, 4 A/B split
float gOptSplitPos = 0.5f; // A/B split divider (0..1)
int gOptScrubSkip = 1;   // video scrub refresh every N-th frame (1 = every frame)
int gOptTheme = 0;       // 0 Classic, 1 Dark, 2 Light
float gOptUiScale = 1.0f; // UI + font scale for HiDPI (0.75 .. 2.0)
int gOptKeyEase = 0;     // 0 linear, 1 smoothstep ease-in-out
bool gWindowKeyframes = false;
float gLastProcessMs = 0.0f;
unsigned int gImageEpoch = 0; // incremented after filter() for texture caches
bool gOptImagesDocked = true;
int gOptTopmost = 0;
int gOptZoom = 2;
int gOptZoomStyle = 0;
int gOptTrackFile = 1;
int gDeviceId = 0;
char gStartupCwd[MAX_PATH] = "";
char gUserConfigDir[MAX_PATH] = "";
// Transient status message shown in the main menu bar (M5/P0.4): kind 1=info,
// 2=error, 3=success. Message expires after a few seconds.
static char gUiStatus[256] = "";
static int gUiStatusKind = 0;
static Uint32 gUiStatusUntil = 0;
static bool s_workspaceDirty = false;
static bool s_quitRequested = false;
static void ui_status_set(int kind, const char *fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	std::vsnprintf(gUiStatus, sizeof(gUiStatus), fmt, args);
	va_end(args);
	gUiStatus[sizeof(gUiStatus) - 1] = 0;
	gUiStatusKind = kind;
	gUiStatusUntil = SDL_GetTicks() + 4000;
}

// Видео-режим
bool gVideoMode = false;
char gVideoFilename[1024] = "";
double gVideoDuration = 0.0;
double gVideoFps = 25.0;
int gVideoFpsNum = 25000;
int gVideoFpsDen = 1000;
int gVideoTotalFrames = 0;
int gVideoCurrentFrame = 0;
int gVideoWidth = 0;
int gVideoHeight = 0;
bool gVideoPlaying = false;
bool gOptVideoLoop = false;
Uint32 gVideoPlayLastTick = 0;
bool gWindowExport = false;
bool gVideoExportActive = false;
float gVideoExportProgress = 0.0f;
int gOptExportScale = 8;
int gOptExportEncoder = 0;
int gOptExportQuality = 17;
int gOptExportFormat = 0;  // 0=mp4, 1=mkv, 2=gif
char gOptExportFilename[1024] = "";
char gOptExportExtraParams[1024] = "";
int gOptExportLoglevel = 0;  // 0=info, 1=error, 2=warning, 3=verbose, 4=debug
bool gOptExportCleanup = true;
bool gOptExportDumpScr = false;  // save per-frame raw dump to temp/scr
bool gOptExportDumpPng = false;  // save per-frame .png to temp/png
int gVideoExportIn = 0;   // first frame to export (inclusive)
int gVideoExportOut = 0;  // last frame to export (inclusive)

// Export queue (P4): jobs captured from the Export window settings, run
// sequentially through start_video_export().
struct ExportQueueJob
{
	char filename[1024];
	int format, encoder, quality, scale, in, out;
};
static std::vector<ExportQueueJob> gExportQueue;
static bool gExportQueueRunning = false;
static void export_apply_job(const ExportQueueJob &j)
{
	_snprintf(gOptExportFilename, sizeof(gOptExportFilename), "%s", j.filename);
	gOptExportFormat = j.format;
	gOptExportEncoder = j.encoder;
	gOptExportQuality = j.quality;
	gOptExportScale = j.scale;
	gVideoExportIn = j.in;
	gVideoExportOut = j.out;
}
int gTimelineDragSide = 0;  // RMB-dragged export marker on timeline: 1=In, 2=Out

static const char *export_format_ext()
{
	switch (gOptExportFormat)
	{
		case 1: return "mkv";
		case 2: return "gif";
		default: return "mp4";
	}
}

// Build default output filename from the loaded video basename:
// "<base>_spmz.<ext>" where ext follows gOptExportFormat. Basename only (CWD).
static void export_set_default_filename()
{
	const char *base = strrchr(gVideoFilename, '\\');
	if (!base) base = strrchr(gVideoFilename, '/');
	if (base) base++; else base = gVideoFilename;
	_snprintf(gOptExportFilename, sizeof(gOptExportFilename) - 12, "%s", base);
	char *dot = strrchr(gOptExportFilename, '.');
	if (dot) *dot = 0;
	strcat(gOptExportFilename, "_spmz.");
	strcat(gOptExportFilename, export_format_ext());
}

// Keep export range valid against the loaded video length.
static void export_clamp_range()
{
	if (gVideoTotalFrames > 1)
	{
		if (gVideoExportIn < 0) gVideoExportIn = 0;
		if (gVideoExportOut < 0) gVideoExportOut = 0;
		if (gVideoExportIn >= gVideoTotalFrames) gVideoExportIn = gVideoTotalFrames - 1;
		if (gVideoExportOut >= gVideoTotalFrames) gVideoExportOut = gVideoTotalFrames - 1;
		if (gVideoExportIn > gVideoExportOut) gVideoExportIn = gVideoExportOut;
	}
	else
	{
		gVideoExportIn = 0;
		gVideoExportOut = 0;
	}
}

int gVideoPendingFrame = -1;  // frame to load after ImGui::Render()
bool gKeyframesSidecarDirty = false;     // sidecar needs a disk write (debounced, 2.3)
Uint32 gKeyframesSidecarLastChange = 0;  // SDL_GetTicks() of the last mark

int gPipeWidth = 0;   // --width for --pipe mode
int gPipeHeight = 0;  // --height for --pipe mode
char gPipeKeysPath[MAX_PATH] = "";  // --keys for --pipe mode
char gPipeDumpScrDir[MAX_PATH] = "";  // --dump-scr dir for --pipe mode
char gPipeDumpPngDir[MAX_PATH] = "";  // --dump-png dir for --pipe mode

// Texture handles
GLuint gTextureOrig, gTextureProc, gTextureSpec, gTextureAttr, gTextureAttr2, gTextureBitm;
bool gGlTextureReady = false;  // true only after GUI initializes SDL/OpenGL

// Bitmaps for the textures
unsigned int gBitmapOrig[1024 * 512];
unsigned int gBitmapProc[1024 * 512];
unsigned int gBitmapSpec[1024 * 512];
unsigned int gBitmapAttr[1024 * 512];
unsigned int gBitmapAttr2[1024 * 512];
unsigned int gBitmapBitm[1024 * 512];

// Floating point version of the processed bitmap, for processing
float gBitmapProcFloat[1024 * 512 * 3];

// Histogram arrays
float gHistogramR[256];
float gHistogramG[256];
float gHistogramB[256];

// Cached histograms (2.5): recomputed once per processed image, not every frame
bool gHistCacheValid = false;
float gHistCacheOrigR[256], gHistCacheOrigG[256], gHistCacheOrigB[256];
float gHistCacheProcR[256], gHistCacheProcG[256], gHistCacheProcB[256];
float gHistCacheSpecR[256], gHistCacheSpecG[256], gHistCacheSpecB[256];

class Modifier;
// Modifier stack
Modifier *gModifierRoot = 0;
// Modifiers are applied in reverse order
Modifier *gModifierApplyStack = 0;

enum MODIFIERS
{
	MOD_SCALEPOS = 1,
	MOD_RGB,
	MOD_YIQ,
	MOD_HSV,
	MOD_NOISE,
	MOD_ORDEREDDITHER,
	MOD_ERRORDIFFUSION,
	MOD_CONTRAST,
	MOD_BLUR,
	MOD_EDGE,
	MOD_MINMAX,
	MOD_QUANTIZE,
	MOD_SUPERBLACK,
	MOD_CURVE,
	MOD_MONODITHER
};

#include "device.h"
#include "imgui_utils.h"
#include "modifier.h"

Device *gDevice = 0;

#include "zxspectrumdevice.h"
#include "zx3x64device.h"
#include "zxhalftiledevice.h"
#include "c64hiresdevice.h"
#include "c64multicolordevice.h"

#include "dither_bridge.h"

#include "scaleposmodifier.h"
#include "rgbmodifier.h"
#include "yiqmodifier.h"
#include "hsvmodifier.h"
#include "noisemodifier.h"
#include "blurmodifier.h"
#include "edgemodifier.h"
#include "quantizemodifier.h"
#include "minmaxmodifier.h"
#include "ordereddithermodifier.h"
#include "errordiffusiondithermodifier.h"
#include "contrastmodifier.h"
#include "superblackmodifier.h"
#include "curvemodifier.h"
#include "monodithermodifier.h"

void update_texture(GLuint aTexture, unsigned int *aBitmap)
{
	// One-shot CLI and pipe mode do not create an OpenGL context; texture
	// uploads are a GUI-only concern.
	if (!gGlTextureReady)
		return;
	glBindTexture(GL_TEXTURE_2D, aTexture);
	//glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1024, 512, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLvoid*)aBitmap);
	glTexSubImage2D(
		GL_TEXTURE_2D,			// target
		0,						// level
		0,						// xofs
		0,						// yofs
		gDevice->mXRes,			// width
		gDevice->mYRes,			// height
		GL_RGBA,				// format
		GL_UNSIGNED_BYTE,		// type
		(GLvoid*)aBitmap);		// data
}

void bitmap_to_float(unsigned int *aBitmap)
{
	core::bitmap_to_float(gDevice->mXRes * gDevice->mYRes, aBitmap, gBitmapProcFloat);
}

int float_to_color(float aR, float aG, float aB)
{
	return core::float_to_color(aR, aG, aB);
}

void float_to_bitmap()
{
	core::float_to_bitmap(gDevice->mXRes * gDevice->mYRes, gBitmapProcFloat, gBitmapProc);
}

void modifier_ui()
{
	Modifier *walker = gModifierRoot;
	Modifier *prev = 0;

	while (walker)
	{
		int ret = walker->ui();
		if (ret == 1) // move down: swap curr with next
		{
			if (walker->mNext)
			{
				Modifier *curr = walker;
				Modifier *next = walker->mNext;
				Modifier *after = next->mNext;
				// prev -> curr -> next -> after   =>   prev -> next -> curr -> after
				curr->mNext = after;
				next->mNext = curr;
				if (prev == 0)
					gModifierRoot = next;
				else
					prev->mNext = next;
				// next is drawn at its new position next frame; curr was just drawn.
				prev = curr;
				walker = after;
			}
			else
			{
				prev = walker;
				walker = walker->mNext;
			}
		}
		else if (ret == 2) // move up: swap prev with curr
		{
			if (prev != 0)
			{
				Modifier *curr = walker;
				Modifier *prevNode = prev;
				Modifier *prevPrev = 0;
				// find node before prev
				Modifier *w = gModifierRoot;
				while (w && w->mNext != prevNode)
					w = w->mNext;
				prevPrev = w;
				Modifier *after = curr->mNext;
				// prevPrev -> prev -> curr -> after   =>   prevPrev -> curr -> prev -> after
				prevNode->mNext = after;
				curr->mNext = prevNode;
				if (prevPrev == 0)
					gModifierRoot = curr;
				else
					prevPrev->mNext = curr;
				// Both rows were already drawn this frame (prev earlier, curr now).
				prev = prevNode;
				walker = after;
			}
			else
			{
				prev = walker;
				walker = walker->mNext;
			}
		}
		else
			if (ret == -1) // delete
			{
				Modifier *t = walker;
				if (prev == 0)
				{
					gModifierRoot = walker->mNext;
				}
				else
				{
					prev->mNext = walker->mNext;
				}
				walker = walker->mNext;
				delete t;
			}
			else // normal op
			{
				prev = walker;
				walker = walker->mNext;
			}
	}
}

void build_applystack()
{
	gModifierApplyStack = gModifierRoot;
	if (gModifierApplyStack)
	{
		gModifierApplyStack->mApplyNext = 0;

		Modifier *walker = gModifierRoot->mNext;
		while (walker)
		{
			walker->mApplyNext = gModifierApplyStack;
			gModifierApplyStack = walker;
			walker = walker->mNext;
		}
	}
}

void process_image()
{
	build_applystack();

	// Skip the initial conversion when an enabled ScalePos is present and will
	// overwrite the float buffer anyway by resampling from gSourceImageData (1.2).
	// Otherwise the conversion result is the base for all other modifiers.
	bool scalePosWillRun = false;
	Modifier *probe = gModifierApplyStack;
	while (probe)
	{
		if (probe->mEnabled && probe->gettype() == MOD_SCALEPOS)
		{
			scalePosWillRun = true;
			break;
		}
		probe = probe->mApplyNext;
	}
	if (!scalePosWillRun || !gDirtyPic || !gSourceImageData)
		bitmap_to_float(gBitmapOrig);

	// ScalePos must be applied FIRST: it resamples from gSourceImageData into
	// gBitmapOrig and calls bitmap_to_float, resetting all float data.
	// All other modifiers work on that resampled base.
	Modifier *walker = gModifierApplyStack;
	while (walker)
	{
		if (walker->mEnabled && walker->gettype() == MOD_SCALEPOS)
		{
			walker->process();
			break;
		}
		walker = walker->mApplyNext;
	}

	// All other modifiers
	walker = gModifierApplyStack;
	while (walker)
	{
		if (walker->mEnabled && walker->gettype() != MOD_SCALEPOS)
			walker->process();
		walker = walker->mApplyNext;
	}

	float_to_bitmap();

	gHistCacheValid = false; // histogram window recomputes on demand (2.5)
}


int mix(int a, int b)
{
	return core::mix_color(a, b);
}


void calc_histogram(unsigned int *src)
{
	int i;
	for (i = 0; i < 256; i++)
	{
		gHistogramR[i] = 0;
		gHistogramG[i] = 0;
		gHistogramB[i] = 0;
	}
	for (i = 0; i < gDevice->mYRes * gDevice->mXRes; i++)
	{
		gHistogramR[(src[i] >> 0) & 0xff]++;
		gHistogramG[(src[i] >> 8) & 0xff]++;
		gHistogramB[(src[i] >> 16) & 0xff]++;
	}
}

static void histogram_to_cache(float *dR, float *dG, float *dB)
{
	memcpy(dR, gHistogramR, sizeof(gHistogramR));
	memcpy(dG, gHistogramG, sizeof(gHistogramG));
	memcpy(dB, gHistogramB, sizeof(gHistogramB));
}

// Should probably add to the end of the list instead of beginning..
void addModifier(Modifier *aNewModifier)
{
	aNewModifier->mNext = gModifierRoot;
	gModifierRoot = aNewModifier;
	gDirty = 1;
}

// Free all modifiers in the stack
void clear_modifiers()
{
	Modifier *walker = gModifierRoot;
	while (walker)
	{
		Modifier *last = walker;
		walker = walker->mNext;
		delete last;
	}
	gModifierRoot = 0;
}

// Serialize Device + Stack into a JSON object (no Config/About — for snapshots)
void serialize_snapshot_to_json(JSON_Object *root)
{
	json_object_dotset_number(root, "Config.gDeviceId", gDeviceId);
	json_object_dotset_string(root, "Device.Name", gDevice->getname());
	gDevice->writeOptions(root);

	Modifier *walker = gModifierApplyStack;
	int number = 0;
	while (walker)
	{
		char path[256], temp[256];
		sprintf(path, "Stack.Item[%d]", number);
		sprintf(temp, "%s.Name", path);
		json_object_dotset_string(root, temp, walker->getname());
		sprintf(temp, "%s.Type", path);
		json_object_dotset_number(root, temp, walker->gettype());
		JSON_Object *item = json_object_dotget_object(root, path);
		walker->serialize_common(item);
		walker->serialize(item);
		walker = walker->mApplyNext;
		number++;
	}
}

// Deserialize Device + Stack from a JSON object (clears existing state)
void deserialize_snapshot_from_json(JSON_Object *root)
{
	// Device
	int deviceId = (int)json_object_dotget_number(root, "Config.gDeviceId");
	if (json_object_dotget_value(root, "Device.Name") != NULL)
	{
		delete gDevice;
		gDevice = 0;
		switch (deviceId)
		{
		case 0: gDevice = new ZXSpectrumDevice; break;
		case 1: gDevice = new ZX3x64Device; break;
		case 2: gDevice = new ZXHalfTileDevice; break;
		case 3: gDevice = new C64HiresDevice; break;
		case 4: gDevice = new C64MulticolorDevice; break;
		default: gDevice = new ZXSpectrumDevice; break;
		}
		gDevice->readOptions(root);
		gDeviceId = deviceId;
	}

	// Stack
	clear_modifiers();
	int number = 0;
	char path[256];
	sprintf(path, "Stack.Item[%d]", number);
	JSON_Object *item = json_object_dotget_object(root, path);

	while (item)
	{
		int m;
		if (json_object_get_value(item, "Type"))
		{
			m = (int)json_object_get_number(item, "Type");
			Modifier *n = 0;
			switch (m)
			{
			case MOD_SCALEPOS: n = new ScalePosModifier; break;
			case MOD_RGB: n = new RGBModifier; break;
			case MOD_YIQ: n = new YIQModifier; break;
			case MOD_HSV: n = new HSVModifier; break;
			case MOD_NOISE: n = new NoiseModifier; break;
			case MOD_ORDEREDDITHER: n = new OrderedDitherModifier; break;
			case MOD_ERRORDIFFUSION: n = new ErrorDiffusionDitherModifier; break;
			case MOD_CONTRAST: n = new ContrastModifier; break;
			case MOD_BLUR: n = new BlurModifier; break;
			case MOD_EDGE: n = new EdgeModifier; break;
			case MOD_MINMAX: n = new MinmaxModifier; break;
			case MOD_QUANTIZE: n = new QuantizeModifier; break;
		case MOD_SUPERBLACK: n = new SuperblackModifier; break;
		case MOD_CURVE: n = new CurveModifier; break;
		case MOD_MONODITHER: n = new MonoDitherModifier; break;
			default:
				number++;
				sprintf(path, "Stack.Item[%d]", number);
				item = json_object_dotget_object(root, path);
				continue;
			}
			addModifier(n);
			n->deserialize_common(item);
			n->deserialize(item);
		}
		number++;
		sprintf(path, "Stack.Item[%d]", number);
		item = json_object_dotget_object(root, path);
	}
}

// ---------- Undo/Redo history (M4) ----------
// Snapshots serialize Device + Stack (same format as the .isw / keyframe
// snapshot helpers). Edits are debounced: a burst of slider drags produces a
// single undo step once the user stops changing values for ~500 ms.
static std::vector<std::string> s_undoStack;
static std::vector<std::string> s_redoStack;
static std::string s_histCurrent;
static std::string s_histPendingBase;
static bool s_histReady = false;
static bool s_histPending = false;
static Uint32 s_histLastEditTick = 0;
static const size_t kHistMax = 64;
static const Uint32 kHistDebounceMs = 500;

// Autosave (M5): periodically write the workspace to img2spec_autosave.isw in
// the startup directory when settings changed; File -> Recover autosave loads it.
int gOptAutosave = 1;
static bool s_autosaveDirty = false;
static Uint32 s_autosaveLastTick = 0;
static const Uint32 kAutosaveIntervalMs = 60000;

static void autosave_path(char *out, size_t cap)
{
	_snprintf(out, cap, "%s" PATH_SEP "img2spec_autosave.isw",
		gUserConfigDir[0] ? gUserConfigDir : gStartupCwd);
}

static std::string history_serialize()
{
	build_applystack();
	JSON_Value *v = json_value_init_object();
	if (!v) return std::string();
	serialize_snapshot_to_json(json_value_get_object(v));
	char *s = json_serialize_to_string(v);
	std::string out = s ? s : "";
	if (s) json_free_serialized_string(s);
	json_value_free(v);
	return out;
}

static void history_reset()
{
	s_undoStack.clear();
	s_redoStack.clear();
	s_histPending = false;
	s_histCurrent = history_serialize();
	s_histReady = true;
}

static void history_commit_pending()
{
	if (!s_histPending) return;
	s_histPending = false;
	s_undoStack.push_back(s_histPendingBase);
	if (s_undoStack.size() > kHistMax)
		s_undoStack.erase(s_undoStack.begin());
	s_redoStack.clear();
}

static void history_note_change()
{
	std::string cur = history_serialize();
	if (!s_histReady)
	{
		s_histReady = true;
		s_histCurrent = cur;
		return;
	}
	if (cur == s_histCurrent) return;
	if (!s_histPending)
	{
		s_histPending = true;
		s_histPendingBase = s_histCurrent;
	}
	s_histCurrent = cur;
	s_histLastEditTick = SDL_GetTicks();
	s_autosaveDirty = true;
	s_workspaceDirty = true;
}

static void history_set_baseline()
{
	s_histCurrent = history_serialize();
	s_histPending = false;
	s_histReady = true;
}

static void history_apply(const std::string &state)
{
	JSON_Value *v = json_parse_string(state.c_str());
	if (!v) return;
	JSON_Object *o = json_value_get_object(v);
	if (o)
		deserialize_snapshot_from_json(o);
	json_value_free(v);
	s_histCurrent = state;
	s_histReady = true;
	s_histPending = false;
	s_autosaveDirty = true;
	s_workspaceDirty = true;
	gDirty = 1;
	gDirtyPic = 1;
}

static bool history_can_undo()
{
	return s_histPending || !s_undoStack.empty();
}

static bool history_can_redo()
{
	return !s_redoStack.empty();
}

static void history_undo()
{
	history_commit_pending();
	if (s_undoStack.empty()) return;
	s_redoStack.push_back(s_histCurrent);
	std::string prev = s_undoStack.back();
	s_undoStack.pop_back();
	history_apply(prev);
}

static void history_redo()
{
	history_commit_pending();
	if (s_redoStack.empty()) return;
	s_undoStack.push_back(s_histCurrent);
	if (s_undoStack.size() > kHistMax)
		s_undoStack.erase(s_undoStack.begin());
	std::string next = s_redoStack.back();
	s_redoStack.pop_back();
	history_apply(next);
}

void loadworkspace(char *aFilename = nullptr)
{
	gDirty = 1;

    const char *FileName;

    if(aFilename)
        FileName = aFilename;
    else if ((FileName = openDialog("Load workspace",
                                    "Image Spectrumizer Workspace (*.isw)\0*.isw\0"
                                            "All Files (" ALL_FILES ")\0" ALL_FILES "\0\0")))
        ;

	if (FileName)
	{
		fprintf(stderr, "DIAG: loadworkspace() loading '%s'\n", FileName);

		JSON_Value *root_value = json_parse_file(FileName);
		if (root_value)
		{
			JSON_Object *root = json_value_get_object(root_value);
			fprintf(stderr, "DIAG: loadworkspace() JSON OK, magic=%s ver=%.0f\n",
				json_object_dotget_string(root, "About.Magic") ? json_object_dotget_string(root, "About.Magic") : "NULL",
				json_object_dotget_number(root, "About.Version"));
			if (_stricmp(json_object_dotget_string(root, "About.Magic"), "0x50534D49") == 0 &&
				json_object_dotget_number(root, "About.Version") == 4)
			{
#define READCONFIG(x) if (json_object_dotget_value(root, "Config." #x) != NULL) x = json_object_dotget_number(root, "Config." #x);
#pragma warning(disable:4244; disable:4800)
				READCONFIG(gWindowAbout);
				READCONFIG(gWindowAttribBitmap);
				READCONFIG(gWindowHelp);
				READCONFIG(gWindowHistograms);
				READCONFIG(gWindowCellInspector);
				READCONFIG(gWindowModifierPalette);
				READCONFIG(gWindowOptions);
				READCONFIG(gWindowZoomedOutput);
				READCONFIG(gWindowZoomedModified);
				READCONFIG(gWindowZoomedInput);
				READCONFIG(gOptShowOriginal);
				READCONFIG(gOptShowModified);
				READCONFIG(gOptShowResult);
				READCONFIG(gOptPreviewMode);
				READCONFIG(gOptScrubSkip);
				READCONFIG(gOptTheme);
				READCONFIG(gOptUiScale);
				READCONFIG(gOptAutosave);
				READCONFIG(gWindowKeyframes);
				READCONFIG(gOptKeyEase);
				READCONFIG(gOptImagesDocked);
				READCONFIG(gOptTrackFile);
				READCONFIG(gOptTopmost);
				READCONFIG(gDeviceId);
#pragma warning(default:4244; default:4800)
#undef READCONFIG
				deserialize_snapshot_from_json(root);
				history_reset();
				s_workspaceDirty = false;
				ui_status_set(1, "Workspace loaded: %s", platform::path_basename(FileName).c_str());
				fprintf(stderr, "DIAG: loadworkspace() loaded, deviceId=%d\n", gDeviceId);
			}
			else
			{
				fprintf(stderr, "DIAG: loadworkspace() magic/version check failed\n");
			}
			json_value_free(root_value);
		}
		else
		{
			fprintf(stderr, "DIAG: loadworkspace() json_parse_file failed\n");
		}
	}
	else
	{
		fprintf(stderr, "DIAG: loadworkspace() FileName is NULL\n");
	}
}


bool saveworkspace_to(const char *FileName)
{
	if (!FileName || !FileName[0]) return false;
	JSON_Value *root_value = json_value_init_object();
	if (!root_value) return false;
	JSON_Object *root = json_value_get_object(root_value);
	json_object_dotset_string(root, "About.WhatIsThis", "Image Spectrumizer " VERSION " workspace file");
	json_object_dotset_string(root, "About.Magic", "0x50534D49");
	json_object_dotset_number(root, "About.Version", 4);

#define WRITECONFIG(x) json_object_dotset_number(root, "Config." #x, x);
	WRITECONFIG(gWindowAbout);
	WRITECONFIG(gWindowAttribBitmap);
	WRITECONFIG(gWindowHelp);
	WRITECONFIG(gWindowHistograms);
	WRITECONFIG(gWindowCellInspector);
	WRITECONFIG(gWindowModifierPalette);
	WRITECONFIG(gWindowOptions);
	WRITECONFIG(gWindowZoomedOutput);
	WRITECONFIG(gWindowZoomedModified);
	WRITECONFIG(gWindowZoomedInput);
	WRITECONFIG(gOptShowOriginal);
	WRITECONFIG(gOptShowModified);
	WRITECONFIG(gOptShowResult);
		WRITECONFIG(gOptPreviewMode);
		WRITECONFIG(gOptScrubSkip);
		WRITECONFIG(gOptTheme);
		WRITECONFIG(gOptUiScale);
		WRITECONFIG(gOptAutosave);
		WRITECONFIG(gWindowKeyframes);
	WRITECONFIG(gOptKeyEase);
	WRITECONFIG(gOptImagesDocked);
	WRITECONFIG(gOptTrackFile);
	WRITECONFIG(gOptTopmost);
	WRITECONFIG(gDeviceId);
#undef WRITECONFIG

	build_applystack();
	serialize_snapshot_to_json(root);

	int rc = json_serialize_to_file_pretty(root_value, FileName);
	json_value_free(root_value);
	return rc == JSONSuccess;
}

void saveworkspace()
{
    const char *FileName;

	if ((FileName = saveDialog("Save workspace",
                               "Image Spectrumizer Workspace (*.isw)\0*.isw\0"
                                       "All Files (" ALL_FILES ")\0" ALL_FILES "\0\0",
                               "isw")))
	{
		if (saveworkspace_to(FileName))
		{
			s_workspaceDirty = false;
			ui_status_set(3, "Workspace saved");
		}
		else
			ui_status_set(2, "Failed to save workspace");
	}
	gDirty = 1;
	gDirtyPic = 1;
}

// Snapshots / presets (M4/M5): save and load Device + Stack only, without
// window layout or other Config settings. Same JSON schema as .isw/keyframe
// snapshots. Named presets live in <startup>/presets/*.json and are listed in
// the Modifiers panel.
void savepreset()
{
	const char *FileName = saveDialog("Save preset",
		"Image Spectrumizer preset (*.json)\0*.json\0"
		"All Files (" ALL_FILES ")\0" ALL_FILES "\0\0",
		"json");
	if (!FileName) return;
	JSON_Value *root_value = json_value_init_object();
	JSON_Object *root = json_value_get_object(root_value);
	json_object_dotset_string(root, "About.WhatIsThis", "Image Spectrumizer " VERSION " preset file");
	json_object_dotset_string(root, "About.Magic", "0x50534D49");
	json_object_dotset_number(root, "About.Version", 4);
	build_applystack();
	serialize_snapshot_to_json(root);
	json_serialize_to_file_pretty(root_value, FileName);
	json_value_free(root_value);
	fprintf(stderr, "DIAG: savepreset() wrote '%s'\n", FileName);
}

static bool preset_dir_path(std::string &dir)
{
	dir = platform::path_join(gUserConfigDir[0] ? gUserConfigDir : gStartupCwd, "presets");
	return true;
}

static bool loadpreset_file(const char *FileName);

void loadpreset()
{
	const char *FileName = openDialog("Load preset",
		"Image Spectrumizer preset (*.json)\0*.json\0"
		"All Files (" ALL_FILES ")\0" ALL_FILES "\0\0");
	if (!FileName) return;
	loadpreset_file(FileName);
}

static const char *gBuiltinPresets[][3] = {
	{ "ZX Spectrum default", "0", "ZXSpectrum" },
	{ "ZX 3x64", "1", "ZX3x64" },
	{ "C64 HiRes", "3", "C64Hires" },
};

static void presets_ensure_builtin()
{
	std::string dir;
	preset_dir_path(dir);
	if (!platform::ensure_dir(dir)) return;
	for (size_t i = 0; i < sizeof(gBuiltinPresets) / sizeof(gBuiltinPresets[0]); i++)
	{
		std::string path = platform::path_join(dir, std::string(gBuiltinPresets[i][0]) + ".json");
		if (platform::file_exists(path)) continue;
		FILE *f = fopen(path.c_str(), "wb");
		if (!f) continue;
		fprintf(f,
			"{\n"
			"  \"About\": {\n"
			"    \"WhatIsThis\": \"Image Spectrumizer " VERSION " preset file\",\n"
			"    \"Magic\": \"0x50534D49\",\n"
			"    \"Version\": 4\n"
			"  },\n"
			"  \"Config\": { \"gDeviceId\": %s },\n"
			"  \"Device\": { \"Name\": \"%s\" },\n"
			"  \"Stack\": {}\n"
			"}\n", gBuiltinPresets[i][1], gBuiltinPresets[i][2]);
		fclose(f);
	}
}

static bool loadpreset_file(const char *FileName)
{
	if (!FileName) return false;
	JSON_Value *root_value = json_parse_file(FileName);
	if (!root_value)
	{
		fprintf(stderr, "DIAG: loadpreset() json_parse_file failed\n");
		ui_status_set(2, "Failed to load preset: %s", platform::path_basename(FileName).c_str());
		return false;
	}
	JSON_Object *root = json_value_get_object(root_value);
	const char *magic = root ? json_object_dotget_string(root, "About.Magic") : NULL;
	double ver = root ? json_object_dotget_number(root, "About.Version") : 0.0;
	bool ok = false;
	if (magic && strcmp(magic, "0x50534D49") == 0 && ver == 4)
	{
		deserialize_snapshot_from_json(root);
		gDirty = 1;
		gDirtyPic = 1;
		history_note_change();
		fprintf(stderr, "DIAG: loadpreset() loaded '%s'\n", FileName);
		ui_status_set(1, "Preset loaded: %s", platform::path_basename(FileName).c_str());
		ok = true;
	}
	else
	{
		fprintf(stderr, "DIAG: loadpreset() invalid preset file\n");
		ui_status_set(2, "Invalid preset file: %s", platform::path_basename(FileName).c_str());
	}
	json_value_free(root_value);
	return ok;
}

static void preset_list_names(std::vector<std::string> &names)
{
	names.clear();
	std::string dir;
	preset_dir_path(dir);
	std::error_code ec;
	std::filesystem::path root = std::filesystem::u8path(dir);
	if (!std::filesystem::is_directory(root, ec))
		return;
	for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
	{
		std::error_code entryEc;
		if (!it->is_regular_file(entryEc))
			continue;
		if (it->path().extension().string() != ".json")
			continue;
		names.push_back(it->path().stem().u8string());
	}
	std::sort(names.begin(), names.end(), [](const std::string &a, const std::string &b)
	{
		return _stricmp(a.c_str(), b.c_str()) < 0;
	});
}

static void preset_sanitize_name(const char *in, char *out, size_t cap)
{
	size_t j = 0;
	for (size_t i = 0; in && in[i] && j + 1 < cap; i++)
	{
		unsigned char c = (unsigned char)in[i];
		bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
			(c >= '0' && c <= '9') || c == '_' || c == '-' || c == ' ';
		out[j++] = ok ? (char)c : '_';
	}
	while (j > 0 && out[j - 1] == ' ') j--;
	out[j] = 0;
}

static bool preset_save_named(const char *name)
{
	char safe[64];
	preset_sanitize_name(name, safe, sizeof(safe));
	if (!safe[0]) return false;
	std::string dir;
	preset_dir_path(dir);
	if (!platform::ensure_dir(dir)) return false;
	std::string path = platform::path_join(dir, std::string(safe) + ".json");
	JSON_Value *root_value = json_value_init_object();
	if (!root_value) return false;
	JSON_Object *root = json_value_get_object(root_value);
	json_object_dotset_string(root, "About.WhatIsThis", "Image Spectrumizer " VERSION " preset file");
	json_object_dotset_string(root, "About.Magic", "0x50534D49");
	json_object_dotset_number(root, "About.Version", 4);
	build_applystack();
	serialize_snapshot_to_json(root);
	int rc = json_serialize_to_file_pretty(root_value, path.c_str());
	json_value_free(root_value);
	fprintf(stderr, "DIAG: preset_save_named() '%s' -> %s\n", safe, path.c_str());
	if (rc == JSONSuccess)
		ui_status_set(3, "Preset saved: %s", safe);
	else
		ui_status_set(2, "Failed to save preset: %s", safe);
	return rc == JSONSuccess;
}

char * mystrdup(char * aString)
{
	int len = 0;
	while (aString[len]) len++;
	char * data = new char[len + 1];
	memcpy(data, aString, len);
	data[len] = 0;
	return data;
}

unsigned int *loadscr(char *aFilename)
{
	unsigned int *data = (unsigned int *)stbi__malloc((192 * 256) * 4);
	unsigned char *t = new unsigned char[32 * 192 + 32 * 24];
	FILE * f = fopen(aFilename, "rb");
	fread(t, 1, 32*192+32*24, f);
	fclose(f);
	int i, j, c;
	for (i = 0, c = 0; i < 192; i++)
	{
		for (j = 0; j < 256; j++, c++)
		{
			int d = (t[SPEC_Y(i)*32 + (j / 8)] << (j & 7)) & 0x80;
			unsigned char a = t[32 * 192 + (i / 8) * 32 + j / 8];
			int idx = a;
			if (!d) idx >>= 3;
			idx &= 7;
			if (a & 0x40)
				idx |= 8;

			data[c] = gSpeccyPalette[idx] | 0xff000000;
		}
	}
	delete[] t;

	gDirty = 1;
	gDirtyPic = 1;

	return data;
}

bool loadimg(char *aFilename = nullptr)
{
    const char *FileName;

    if(aFilename)
        FileName = aFilename;
    else if ((FileName = openDialog("Load image",
                                    "All supported types\0*.png;*.jpg;*.jpeg;*.tga;*.bmp;*.psd;*.gif;*.hdr;*.pic;*.pnm;*.scr\0"
                                            "PNG (*.png)\0*.png\0"
                                            "JPG (*.jpg)\0*.jpg;*.jpeg\0"
                                            "TGA (*.tga)\0*.tga\0"
                                            "BMP (*.bmp)\0*.bmp\0"
                                            "PSD (*.psd)\0*.psd\0"
                                            "GIF (*.gif)\0*.gif\0"
                                            "HDR (*.hdr)\0*.hdr\0"
                                            "PIC (*.pic)\0*.pic\0"
                                            "PNM (*.pnm)\0*.pnm\0"
                                            "SCR (*.scr)\0*.scr\0"
                                            "All Files (" ALL_FILES ")\0" ALL_FILES "\0\0")))
        ;

	if (FileName)
	{
		FILE *f = fopen(FileName, "rb");
		if (!f)
			return false;
		fseek(f, 0, SEEK_END);
		int len = ftell(f);
		fclose(f);

		// gSourceImageName may be the same pointer as aFilename, so freeing it first
		// and then trying to duplicate it to itself might... well..
		char *name = mystrdup((char *)FileName);
		int n, iters = 0, x, y;
		unsigned int *data = 0;
		while (data == 0 && iters < 16)
		{
			data = (unsigned int*)stbi_load(name, &x, &y, &n, 4);
			if (data == 0)
				platform::sleep_ms(20);
			iters++;
		}

		if (data == 0)
		{
			if (len == (32 * 192 + 32 * 24))
			{
				data = loadscr(name);
				x = 256;
				y = 192;
			}
			else
			{
				delete[] name;
				return false;
			}
		}

		gSourceImageX = x;
		gSourceImageY = y;

		if (gSourceImageName)
			delete[] gSourceImageName;
		gSourceImageName = name;
		if (gSourceImageData)
			stbi_image_free(gSourceImageData);
		gSourceImageData = data;


		int i, j;
		for (i = 0; i < gDevice->mYRes; i++)
		{
			for (j = 0; j < gDevice->mXRes; j++)
			{
				int pix = 0xff000000;
				if (j < gSourceImageX && i < gSourceImageY)
					pix = gSourceImageData[i * gSourceImageX + j] | 0xff000000;
				gBitmapOrig[i * gDevice->mXRes + j] = pix;
			}
		}

		update_texture(gTextureOrig, gBitmapOrig);
		
		gSourceImageDate = getFileDate(gSourceImageName);
		gDirty = 1;
		gDirtyPic = 1;
		return true;
	}
	gDirty = 1;
	gDirtyPic = 1;
	return false;
}

void generateimg()
{
	int x, y;
	float re0 = -0.7f;
	float im0 = 0.27f;

	for (x = 0; x < gDevice->mXRes; x++)
	{
		for (y = 0; y < gDevice->mYRes; y++)
		{
			float re2 = 1.5f * (x - gDevice->mXRes / 2) / (0.5f * gDevice->mXRes);
			float im2 = (y - gDevice->mYRes / 2) / (0.5f * gDevice->mYRes);
			int iter = 0;
			while (iter < 100)
			{
				iter++;

				float re1 = re2;
				float im1 = im2;

				re2 = re1 * re1 - im1 * im1 + re0;
				im2 = 2 * re1 * im1 + im0;

				if ((re2 * re2 + im2 * im2) > 4) break;
			}
			gBitmapOrig[y * gDevice->mXRes + x] = 0xff000000 | ((iter == 100) ? 0 : ((int)(sin(iter * 0.179) * 120 + 120) << 16) | ((int)(sin(iter * 0.13) * 120 + 120) << 8) | ((int)(sin(iter * 0.1) * 120 + 120) << 0));
		}
	}

	// Keep the generated image as the source image for modifiers that
	// resample from gSourceImageData (ScalePos), matching the loaded-image
	// path. Without this Scale/Position had no effect on the startup fractal.
	if (!gSourceImageData || gSourceImageX != gDevice->mXRes || gSourceImageY != gDevice->mYRes)
	{
		if (gSourceImageData)
			stbi_image_free(gSourceImageData);
		gSourceImageData = (unsigned int *)malloc((size_t)gDevice->mXRes * (size_t)gDevice->mYRes * 4);
	}
	gSourceImageX = gDevice->mXRes;
	gSourceImageY = gDevice->mYRes;
	if (gSourceImageData)
		memcpy(gSourceImageData, gBitmapOrig, (size_t)gDevice->mXRes * (size_t)gDevice->mYRes * 4);

	update_texture(gTextureOrig, gBitmapOrig);
	gDirty = 1;
	gDirtyPic = 1;

}


void savepng(char *aFilename = nullptr)
{
    const char *FileName;

    if(aFilename)
        FileName = aFilename;
    else if ((FileName = saveDialog("Save png",
                        "PNG (*.png)\0*.png\0"
                        "All Files (" ALL_FILES ")\0" ALL_FILES "\0\0",
                        "png")))
        ;

	if (FileName)
	{
		stbi_write_png(FileName, gDevice->mXRes, gDevice->mYRes, 4, gBitmapSpec, gDevice->mXRes * 4);
	}
}


void savescr(char *aFilename = nullptr)
{
    const char *FileName;

    if(aFilename)
        FileName = aFilename;
    else if ((FileName = saveDialog("Save scr",
                                    "scr (*.scr)\0*.scr\0"
                                    "All Files (" ALL_FILES ")\0" ALL_FILES "\0\0",
                                    "scr")))
        ;

    if (FileName)
    {
        FILE * f = fopen(FileName, "wb");
        gDevice->savescr(f);
        fclose(f);
    }
}

void saveh(char *aFilename = 0)
{
    const char *FileName;

    if(aFilename)
        FileName = aFilename;
    else if ((FileName = saveDialog("Save h",
                                    "C header (*.h)\0*.h\0"
                                            "All Files (" ALL_FILES ")\0" ALL_FILES "\0\0",
                                    "h")))
        ;

    if (FileName)
    {
        FILE * f = fopen(FileName, "w");
        gDevice->saveh(f);
        fclose(f);
    }
}


void saveinc(char *aFilename = 0)
{
    const char *FileName;

    if(aFilename)
        FileName = aFilename;
    else if ((FileName = saveDialog("Save inc",
                                    "inc (*.inc)\0*.inc\0"
                                            "All Files (" ALL_FILES ")\0" ALL_FILES "\0\0",
                                    "inc")))
        ;

    if (FileName)
    {
        FILE * f = fopen(FileName, "w");
        gDevice->saveinc(f);
        fclose(f);
    }
}


/*

void calccrap()
{
	FILE * f = fopen("test.h", "w");
	int i, j;
	for (i = 0; i < 8; i++)
	{
		for (j = 0; j < 8; j++)
		{
			fprintf(f, "0x%06x,\n", mix(gSpeccyPalette[i], gSpeccyPalette[j]));
		}
	}
	fprintf(f, "\n");
	for (i = 0; i < 8; i++)
	{
		for (j = 0; j < 8; j++)
		{
			fprintf(f, "0x%06x,\n", mix(gSpeccyPalette[i], gSpeccyPalette[j + 8]));
		}
	}
	fprintf(f, "\n");
	for (i = 0; i < 8; i++)
	{
		for (j = 0; j < 8; j++)
		{
			fprintf(f, "0x%06x,\n", mix(gSpeccyPalette[i + 8], gSpeccyPalette[j + 8]));
		}
	}
	fclose(f);
	exit(0);
}

void measurecrap()
{
	int x, y, n;
	unsigned char *data = stbi_load("grid.png", &x, &y, &n, 4);
	FILE * f = fopen("test.h", "w");
	int i, j, k, l;
	for (i = 0; i < 12; i++)
	{
		for (j = 0; j < 16; j++)
		{
			float r = 0, g = 0, b = 0;
			for (k = 1; k < y/12-2; k++)
			{
				for (l = 1; l < x/16-2; l++)
				{
					r += (float)data[((i * (y / 12) + k)*x + j*(x / 16) + l) * 4 + 2] / (((y / 12)-2) * ((x / 16)-2));
					g += (float)data[((i * (y / 12) + k)*x + j*(x / 16) + l) * 4 + 1] / (((y / 12)-2) * ((x / 16)-2));
					b += (float)data[((i * (y / 12) + k)*x + j*(x / 16) + l) * 4 + 0] / (((y / 12)-2) * ((x / 16)-2));
				}
			}
			int color = ((int)floor(r * 1) << 16) | ((int)floor(g * 1) << 8) | ((int)floor(b * 1) << 0);
			fprintf(f, "0x%06x, // %d\n", color, i * 16 + j);
		}
	}
	fclose(f);
	exit(0);
}
*/

// Forward declarations for keyframe functions (defined after load_video)
static void keyframe_clear();
static void keyframe_load_sidecar();
static void keyframe_apply(int frame);
static void keyframe_save_sidecar();
static void keyframe_flush_sidecar();

#include "keyframemanager.h"

#include "videopipeline.h"

int pipe_mode = 0;

#include "exportmanager.h"

static void pipe_ensure_dir(const char *path)
{
	if (!path || !path[0])
		return;
	platform::ensure_dir(path);
}

// Save one processed frame: raw device dump (frame%06d.<dumpext>) and/or PNG.
// Called from pipe_loop() after process_image() + gDevice->filter(), so
// gBitmapSpec and the device bitmap/attributes hold the current frame.
static void pipe_dump_frame(int frame)
{
	if (!gPipeDumpScrDir[0] && !gPipeDumpPngDir[0])
		return;
	char path[MAX_PATH + 64];
	if (gPipeDumpScrDir[0])
	{
		_snprintf(path, sizeof(path), "%s" PATH_SEP "frame%06d.%s",
			gPipeDumpScrDir, frame, gDevice->dumpext());
		FILE *f = fopen(path, "wb");
		if (f)
		{
			gDevice->savescr(f);
			fclose(f);
		}
		else
			fprintf(stderr, "pipe dump: cannot write '%s'\n", path);
	}
	if (gPipeDumpPngDir[0])
	{
		_snprintf(path, sizeof(path), "%s" PATH_SEP "frame%06d.png",
			gPipeDumpPngDir, frame);
		if (!stbi_write_png(path, gDevice->mXRes, gDevice->mYRes, 4,
			gBitmapSpec, gDevice->mXRes * 4))
			fprintf(stderr, "pipe dump: cannot write '%s'\n", path);
	}
}

void pipe_loop()
{
	int dw = gDevice->mXRes;
	int dh = gDevice->mYRes;
	int dpixels = dw * dh;

	fprintf(stderr, "DIAG: pipe_loop() device=%s res=%dx%d pipeRes=%dx%d\n",
		gDevice ? gDevice->getname() : "NULL", dw, dh, gPipeWidth, gPipeHeight);

	// Load keyframes if provided via --keys. The shared loader sorts by
	// frame and drops duplicate frames so step/interpolation lookups work
	// regardless of entry order in the file.
	bool hasKeys = false;
	if (gPipeKeysPath[0])
	{
		int loaded = keyframe_load_keys_file(gPipeKeysPath);
		hasKeys = loaded > 0;
		if (hasKeys)
			fprintf(stderr, "DIAG: pipe_loop() loaded %d keyframes from %s\n", loaded, gPipeKeysPath);
	}

	{
		int mc = 0;
		Modifier *w = gModifierRoot;
		while (w) { mc++; w = w->mNext; }
		fprintf(stderr, "DIAG: pipe_loop() modifier count = %d\n", mc);
	}

	platform::set_binary_stdio();

	// Large buffer for stdin (read frames from decoder), default stdout (fflush per frame)
	setvbuf(stdin, NULL, _IOFBF, 16 * 1024 * 1024);

	// Use original resolution from --width/--height if provided, else device res
	int sw = gPipeWidth > 0 ? gPipeWidth : dw;
	int sh = gPipeHeight > 0 ? gPipeHeight : dh;
	int spixels = sw * sh;

	unsigned char *buf = new unsigned char[spixels * 3];
	unsigned char *frame_out = new unsigned char[dpixels * 4];
	unsigned int *sourceBuf = 0;
	int sourceCap = 0;
	int frameCount = 0;
	while (fread(buf, 1, spixels * 3, stdin) == (size_t)(spixels * 3))
	{
		// Store full-resolution source for modifiers (ScalePos etc.).
		// The buffer is reused across frames; only grow it when the input
		// resolution increases.
		if (sourceCap < spixels)
		{
			free(sourceBuf);
			sourceBuf = (unsigned int *)malloc((size_t)spixels * 4);
			sourceCap = spixels;
		}
		gSourceImageData = sourceBuf;
		gSourceImageX = sw;
		gSourceImageY = sh;
		if (gSourceImageData)
			core::rgb24_to_word(spixels, buf, gSourceImageData);

		// Copy center-clipped version into device buffer
		if (sw == dw && sh == dh && gSourceImageData)
		{
			memcpy(gBitmapOrig, gSourceImageData, (size_t)dpixels * 4);
		}
		else
		{
			for (int y = 0; y < dh; y++)
			{
				for (int x = 0; x < dw; x++)
				{
					unsigned int pix = 0xff000000;
					if (x < sw && y < sh && gSourceImageData)
						pix = gSourceImageData[y * sw + x];
					gBitmapOrig[y * dw + x] = pix;
				}
			}
		}

		gDirtyPic = 1;
		gDirty = 1;

		// Apply effective keyframe for this frame if keys exist
		if (hasKeys)
			keyframe_apply(frameCount);

		process_image();
		gDevice->filter();
		pipe_dump_frame(frameCount);
		gDirty = 0;
		gDirtyPic = 0;

		// Build RGBA output buffer: one fwrite + fflush per frame
		core::words_to_rgba_bytes(dpixels, gBitmapSpec, frame_out);
		fwrite(frame_out, 1, dpixels * 4, stdout);
		fflush(stdout);
		frameCount++;
	}
	delete[] frame_out;
	fprintf(stderr, "DIAG: pipe_loop() processed %d frames\n", frameCount);
	delete[] buf;
	free(sourceBuf);
	gSourceImageData = 0;
}

// Updates the cell inspector target from the currently hovered preview image
// (main Original/Modified/Result views). view: 0=Result, 1=Modified, 2=Original.
static void update_hover_cell_from_item(int view)
{
	if (!gDevice) return;
	ImVec2 mn = ImGui::GetItemRectMin();
	ImVec2 mx = ImGui::GetItemRectMax();
	ImVec2 mp = ImGui::GetMousePos();
	float w = mx.x - mn.x, h = mx.y - mn.y;
	if (w <= 0.0f || h <= 0.0f) return;
	int px = (int)((mp.x - mn.x) / w * (float)gDevice->mXRes);
	int py = (int)((mp.y - mn.y) / h * (float)gDevice->mYRes);
	if (px < 0) px = 0;
	if (px >= gDevice->mXRes) px = gDevice->mXRes - 1;
	if (py < 0) py = 0;
	if (py >= gDevice->mYRes) py = gDevice->mYRes - 1;
	int cellht = gDevice->cell_height();
	if (cellht < 1) cellht = 8;
	gHoverCellX = px / 8;
	gHoverCellY = py / cellht;
	gHoverView = view;
}

// True when the live Device+Stack state differs from the keyframe at frame.
static bool keyframe_live_differs_from_key(int frame)
{
	int idx = keyframe_find_exact(frame);
	if (idx < 0 || !gKeyframes[idx].snapshot) return false;
	build_applystack();
	JSON_Value *live = json_value_init_object();
	if (!live) return false;
	serialize_snapshot_to_json(json_value_get_object(live));
	int eq = json_value_equals(live, gKeyframes[idx].snapshot);
	json_value_free(live);
	return eq == 0;
}

static void apply_ui_style()
{
	ImGuiStyle st = ImGuiStyle();
	ImGui::GetStyle() = st;
	if (gOptTheme == 1) ImGui::StyleColorsDark();
	else if (gOptTheme == 2) ImGui::StyleColorsLight();
	else ImGui::StyleColorsClassic();
	if (gOptUiScale < 0.75f) gOptUiScale = 0.75f;
	if (gOptUiScale > 2.0f) gOptUiScale = 2.0f;
	ImGui::GetStyle().FontScaleMain = gOptUiScale;
	ImGui::GetStyle().ScaleAllSizes(gOptUiScale);
}

static int batch_format_kind(const std::string &fmt)
{
	if (fmt == "png") return 0;
	if (fmt == "scr") return 1;
	if (fmt == "h") return 2;
	if (fmt == "inc") return 3;
	return -1;
}

static const char *batch_format_ext(int kind)
{
	if (kind == 0) return "png";
	if (kind == 1) return gDevice->dumpext();
	if (kind == 2) return "h";
	return "inc";
}

static void batch_export_one(int kind, const char *outPath)
{
	if (kind == 0) savepng((char *)outPath);
	else if (kind == 1) savescr((char *)outPath);
	else if (kind == 2) saveh((char *)outPath);
	else saveinc((char *)outPath);
}

// --batch-stdin: read JSON lines {"input":"...","output":"...","format":"png"}
// from stdin, apply the loaded workspace/preset and write each result.
static int run_batch_stdin()
{
	char line[4096];
	int ok = 0, failed = 0;
	while (fgets(line, sizeof(line), stdin))
	{
		size_t len = strlen(line);
		while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r' || line[len - 1] == ' '))
			line[--len] = 0;
		if (len == 0) continue;
		JSON_Value *v = json_parse_string(line);
		if (!v)
		{
			fprintf(stderr, "batch-stdin: invalid JSON line\n");
			failed++;
			continue;
		}
		JSON_Object *o = json_value_get_object(v);
		const char *inPath = o ? json_object_get_string(o, "input") : NULL;
		const char *outPath = o ? json_object_get_string(o, "output") : NULL;
		const char *fmt = o ? json_object_get_string(o, "format") : NULL;
		int kind = batch_format_kind(fmt ? fmt : "png");
		if (!inPath || !outPath || kind < 0)
		{
			fprintf(stderr, "batch-stdin: missing input/output or bad format\n");
			json_value_free(v);
			failed++;
			continue;
		}
		// Ensure parent directory exists for the output file.
		std::string outParent = std::filesystem::u8path(outPath).parent_path().u8string();
		if (!outParent.empty())
			platform::ensure_dir(outParent);
		if (!loadimg((char *)inPath))
		{
			fprintf(stderr, "batch-stdin: failed to load '%s'\n", inPath);
			failed++;
		}
		else
		{
			process_image();
			gDevice->filter();
			batch_export_one(kind, outPath);
			ok++;
		}
		json_value_free(v);
	}
	fprintf(stderr, "batch-stdin: %d converted, %d failed\n", ok, failed);
	return failed ? 1 : 0;
}

// Batch folder conversion (P4): process every image in inDir and write the
// selected export format into outDir. No GUI / SDL required.
static int run_batch_convert(const std::string &inDir, const std::string &outDir, const std::string &fmt, bool recursive)
{
	int kind = batch_format_kind(fmt);
	if (kind < 0)
	{
		fprintf(stderr, "batch: unknown format '%s' (use png|scr|h|inc)\n", fmt.c_str());
		return 2;
	}
	const char *ext = batch_format_ext(kind);
	std::error_code ec;
	std::filesystem::path root = std::filesystem::u8path(inDir);
	if (!std::filesystem::is_directory(root, ec))
	{
		fprintf(stderr, "batch: input directory not found: %s\n", inDir.c_str());
		return 1;
	}
	if (!platform::ensure_dir(outDir))
	{
		fprintf(stderr, "batch: cannot create output directory: %s\n", outDir.c_str());
		return 1;
	}
	std::vector<std::filesystem::path> files;
	if (recursive)
	{
		for (std::filesystem::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
		{
			std::error_code fec;
			if (it->is_regular_file(fec))
				files.push_back(it->path());
		}
	}
	else
	{
		for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
		{
			std::error_code fec;
			if (it->is_regular_file(fec))
				files.push_back(it->path());
		}
	}
	std::sort(files.begin(), files.end());
	int ok = 0, failed = 0;
	std::string prefix = recursive ? "sub_" : "";
	for (const auto &p : files)
	{
		std::string inPath = p.u8string();
		std::string extLower = platform::path_extension_lower(inPath);
		if (extLower == ".isw" || extLower == ".json")
			continue;
		std::string stem = prefix + p.stem().u8string();
		std::string outPath = platform::path_join(outDir, stem + "." + ext);
		if (!loadimg((char *)inPath.c_str()))
		{
			fprintf(stderr, "batch: failed to load '%s'\n", inPath.c_str());
			failed++;
			continue;
		}
		process_image();
		gDevice->filter();
		batch_export_one(kind, outPath.c_str());
		ok++;
	}
	fprintf(stderr, "batch: %d converted, %d failed -> %s\n", ok, failed, outDir.c_str());
	return failed ? 1 : 0;
}

// Build the default docking layout: previews in the centre, modifier stack on
// the right, add/options on the left, histograms/attributes at the bottom.
static void build_default_dock_layout(ImGuiID dockspace_id)
{
	ImGuiViewport* vp = ImGui::GetMainViewport();
	ImVec2 dsSize = vp->WorkSize;
	if (dsSize.x < 200.0f || dsSize.y < 200.0f)
		dsSize = ImVec2(1600.0f, 800.0f);
	ImGui::DockBuilderRemoveNode(dockspace_id);
	ImGui::DockBuilderAddNode(dockspace_id, ImGuiDockNodeFlags_DockSpace);
	ImGui::DockBuilderSetNodeSize(dockspace_id, dsSize);
	ImGuiID dock_main = dockspace_id;
	ImGuiID dock_left = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Left, 0.17f, NULL, &dock_main);
	ImGuiID dock_right = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Right, 0.34f, NULL, &dock_main);
	ImGuiID dock_bottom = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Down, 0.26f, NULL, &dock_main);
	ImGui::DockBuilderDockWindow("Image", dock_main);
	ImGui::DockBuilderDockWindow("Zoomed output", dock_main);
	ImGui::DockBuilderDockWindow("Zoomed modified", dock_main);
	ImGui::DockBuilderDockWindow("Zoomed input", dock_main);
	ImGui::DockBuilderDockWindow("Modifiers", dock_right);
	ImGui::DockBuilderDockWindow("Export video", dock_right);
	ImGui::DockBuilderDockWindow("Keyframes", dock_right);
	ImGui::DockBuilderDockWindow("Add Modifiers", dock_left);
	ImGui::DockBuilderDockWindow("Options", dock_left);
	ImGui::DockBuilderDockWindow("Attrib/bitmap", dock_bottom);
	ImGui::DockBuilderDockWindow("Histograms", dock_bottom);
	ImGui::DockBuilderDockWindow("Cell inspector", dock_bottom);
	ImGui::DockBuilderFinish(dockspace_id);
}

int main(int aParamc, char**aParams)
{
	SDL_SysWMinfo wminfo;

	GetCurrentDirectoryA(MAX_PATH, gStartupCwd);
	{
		std::string cfg = platform::user_config_dir();
		_snprintf(gUserConfigDir, sizeof(gUserConfigDir), "%s", cfg.c_str());
	}
	presets_ensure_builtin();

#ifdef _WIN32
	AddVectoredExceptionHandler(0, exportVectoredHandler);
#endif

	gDevice = new ZXSpectrumDevice;

	// Auto-load conv.isw if present in startup directory
	char convPath[MAX_PATH];
	_snprintf(convPath, MAX_PATH, "%s" PATH_SEP "conv.isw", gStartupCwd);
	if (GetFileAttributesA(convPath) != INVALID_FILE_ATTRIBUTES)
	{
		fprintf(stderr, "DIAG: main() auto-loading '%s'\n", convPath);
		loadworkspace(convPath);
	}

	// Parse CLI before touching SDL/OpenGL: --pipe and one-shot exports
	// (-p/-h/-i/-s) never initialize the GUI.
	core::CliOptions opts = core::parse_cli(aParamc, aParams);
	pipe_mode = opts.pipe_mode ? 1 : 0;
	gPipeWidth = opts.pipe_width;
	gPipeHeight = opts.pipe_height;
	if (!opts.keys_path.empty())
		_snprintf(gPipeKeysPath, sizeof(gPipeKeysPath), "%s", opts.keys_path.c_str());
	if (!opts.dump_scr_dir.empty())
	{
		_snprintf(gPipeDumpScrDir, sizeof(gPipeDumpScrDir), "%s", opts.dump_scr_dir.c_str());
		pipe_ensure_dir(gPipeDumpScrDir);
	}
	if (!opts.dump_png_dir.empty())
	{
		_snprintf(gPipeDumpPngDir, sizeof(gPipeDumpPngDir), "%s", opts.dump_png_dir.c_str());
		pipe_ensure_dir(gPipeDumpPngDir);
	}
	if (opts.interpolate)
		gOptInterpolateKeys = 1;

	for (size_t pi = 0; pi < opts.positional.size(); ++pi)
	{
		const std::string& arg = opts.positional[pi];
		fprintf(stderr, "DIAG: main() loading arg '%s'\n", arg.c_str());
		// Dispatch by extension so .isw workspaces are never passed to the
		// image decoder (removes the 16x20ms retry delay on workspace loads).
		if (platform::path_extension_lower(arg) == ".isw")
		{
			loadworkspace((char*)arg.c_str());
		}
		else
		{
			if (!loadimg((char*)arg.c_str()))
				loadworkspace((char*)arg.c_str());
		}
	}

	if (!opts.preset_path.empty())
	{
		if (!loadpreset_file(opts.preset_path.c_str()))
			fprintf(stderr, "DIAG: main() preset load failed: %s\n", opts.preset_path.c_str());
	}

	if (opts.batch_stdin)
		return run_batch_stdin();

	if (!opts.batch_in.empty() && !opts.batch_out.empty())
		return run_batch_convert(opts.batch_in, opts.batch_out, opts.batch_format, opts.batch_recursive);

	// --pipe mode: workspace loaded above, now enter pipe loop (no SDL/GL)
	if (pipe_mode)
	{
		fprintf(stderr, "DIAG: main() --pipe mode, device=%s res=%dx%d gPipeWidth=%d gPipeHeight=%d\n",
			gDevice ? gDevice->getname() : "NULL",
			gDevice ? gDevice->mXRes : 0,
			gDevice ? gDevice->mYRes : 0,
			gPipeWidth, gPipeHeight);
		pipe_loop();
		return 0;
	}

	// One-shot CLI export: process and write without initializing SDL/OpenGL.
	if (opts.export_kind != core::EXPORT_NONE)
	{
		if (opts.export_path.empty())
			return 0;
		process_image();
		gDevice->filter();
		switch (opts.export_kind)
		{
		case core::EXPORT_PNG: savepng((char*)opts.export_path.c_str()); break;
		case core::EXPORT_HEADER: saveh((char*)opts.export_path.c_str()); break;
		case core::EXPORT_INCLUDE: saveinc((char*)opts.export_path.c_str()); break;
		case core::EXPORT_SCR: savescr((char*)opts.export_path.c_str()); break;
		}
		return 0;
	}

	// Hidden workspace autosave save/load self-test (CTest autosave_selftest).
	for (int ai = 1; ai < aParamc; ai++)
	{
		if (aParams[ai] && strcmp(aParams[ai], "--autosave-selftest") == 0)
		{
			clear_modifiers();
			delete gDevice;
			gDevice = new ZXSpectrumDevice;
			gDeviceId = 0;
			RGBModifier *rgb = new RGBModifier;
			rgb->mR = 0.33f;
			addModifier(rgb);
			std::string path = platform::path_join(
				gUserConfigDir[0] ? gUserConfigDir : gStartupCwd, "_selftest_autosave.isw");
			if (!saveworkspace_to(path.c_str()))
			{
				fprintf(stderr, "FAIL autosave: saveworkspace_to failed\n");
				return 1;
			}
			clear_modifiers();
			delete gDevice;
			gDevice = new ZXSpectrumDevice;
			loadworkspace((char *)path.c_str());
			platform::remove_file(path);
			RGBModifier *r = dynamic_cast<RGBModifier*>(gModifierRoot);
			if (!r || fabs(r->mR - 0.33f) > 1e-4f)
			{
				fprintf(stderr, "FAIL autosave: restored state mismatch\n");
				return 1;
			}
			fprintf(stderr, "PASS autosave: workspace save/load roundtrip ok\n");
			return 0;
		}
	}

	// Hidden cell inspector self-test (CTest cell_selftest); no window required.
	for (int ai = 1; ai < aParamc; ai++)
	{
		if (aParams[ai] && strcmp(aParams[ai], "--cell-selftest") == 0)
		{
			clear_modifiers();
			delete gDevice;
			ZXSpectrumDevice *zx = new ZXSpectrumDevice;
			gDevice = zx;
			gDeviceId = 0;
			zx->mOptCellSize = 0;
			zx->mSpectrumAttributes[0] = (unsigned char)(3 | (4 << 3) | 64);
			gBitmapOrig[0] = 0x0000C0;
			gBitmapProc[0] = 0x00C000;
			gBitmapSpec[0] = 0x000000;
			char ibuf[512];
			ibuf[0] = 0;
			zx->cell_inspect(0, 0, 0, ibuf, sizeof(ibuf));
			if (!strstr(ibuf, "attr 0x63") || !strstr(ibuf, "ink #") || !strstr(ibuf, "paper #"))
			{
				fprintf(stderr, "FAIL cell: unexpected inspect output: %s\n", ibuf);
				return 1;
			}
			zx->mOptCellSize = 1;
			if (zx->cell_height() != 4) { fprintf(stderr, "FAIL cell: cell_height != 4\n"); return 1; }
			zx->cell_inspect(999, 0, 0, ibuf, sizeof(ibuf));
			if (!strstr(ibuf, "Hover a cell")) { fprintf(stderr, "FAIL cell: invalid cell text\n"); return 1; }
			fprintf(stderr, "PASS cell: inspector attributes and cell_height ok\n");
			return 0;
		}
	}

	// Hidden preset list self-test (CTest preset_selftest); no window required.
	for (int ai = 1; ai < aParamc; ai++)
	{
		if (aParams[ai] && strcmp(aParams[ai], "--preset-selftest") == 0)
		{
			clear_modifiers();
			delete gDevice;
			gDevice = new ZXSpectrumDevice;
			gDeviceId = 0;
			RGBModifier *rgb = new RGBModifier;
			rgb->mR = 0.4f;
			addModifier(rgb);
			build_applystack();
			if (!preset_save_named("_selftest_preset"))
			{
				fprintf(stderr, "FAIL preset: save failed\n");
				return 1;
			}
			std::vector<std::string> names;
			preset_list_names(names);
			bool found = false;
			for (size_t i = 0; i < names.size(); i++)
				if (names[i] == "_selftest_preset") found = true;
			if (!found)
			{
				fprintf(stderr, "FAIL preset: saved preset not listed\n");
				return 1;
			}
			clear_modifiers();
			delete gDevice;
			gDevice = new ZXSpectrumDevice;
			std::string dir;
			preset_dir_path(dir);
			std::string p = platform::path_join(dir, "_selftest_preset.json");
			if (!loadpreset_file(p.c_str()))
			{
				fprintf(stderr, "FAIL preset: load failed\n");
				platform::remove_file(p);
				return 1;
			}
			RGBModifier *r = dynamic_cast<RGBModifier*>(gModifierRoot);
			if (!r || fabs(r->mR - 0.4f) > 1e-4f)
			{
				fprintf(stderr, "FAIL preset: restored mR mismatch\n");
				platform::remove_file(p);
				return 1;
			}
			platform::remove_file(p);
			fprintf(stderr, "PASS preset: save/list/load ok\n");
			return 0;
		}
	}

	// Hidden Undo/Redo self-test (CTest history_selftest); no window required.
	for (int ai = 1; ai < aParamc; ai++)
	{
		if (aParams[ai] && strcmp(aParams[ai], "--history-selftest") == 0)
		{
			clear_modifiers();
			delete gDevice;
			gDevice = new ZXSpectrumDevice;
			gDeviceId = 0;
			history_reset();
			auto fail = [](const char *msg, int a, int b) -> int
			{
				fprintf(stderr, "FAIL history: %s (got %d, expected %d)\n", msg, a, b);
				return 1;
			};
			RGBModifier *rgb = new RGBModifier;
			rgb->mR = 0.25f;
			addModifier(rgb);
			gDirty = 1;
			history_note_change();
			history_commit_pending();
			if (s_undoStack.size() != 1) return fail("undo count after add", (int)s_undoStack.size(), 1);
			rgb->mR = 0.75f;
			gDirty = 1;
			history_note_change();
			history_commit_pending();
			if (s_undoStack.size() != 2) return fail("undo count after edit", (int)s_undoStack.size(), 2);
			// undo edit: back to 0.25
			history_undo();
			RGBModifier *r1 = dynamic_cast<RGBModifier*>(gModifierRoot);
			if (!r1) return fail("stack after undo", 0, 1);
			if (fabs(r1->mR - 0.25f) > 1e-4f) return fail("mR after undo1", (int)(r1->mR * 1000), 250);
			if (s_redoStack.size() != 1) return fail("redo count after undo1", (int)s_redoStack.size(), 1);
			// undo add: empty stack
			history_undo();
			if (gModifierRoot != 0) return fail("stack after undo2", 1, 0);
			// redo add then redo edit: 0.75
			history_redo();
			history_redo();
			RGBModifier *r2 = dynamic_cast<RGBModifier*>(gModifierRoot);
			if (!r2) return fail("stack after redo", 0, 1);
			if (fabs(r2->mR - 0.75f) > 1e-4f) return fail("mR after redo2", (int)(r2->mR * 1000), 750);
			// debounced burst of edits -> single undo step
			size_t before = s_undoStack.size();
			r2->mR = 0.10f; history_note_change();
			r2->mR = 0.20f; history_note_change();
			r2->mR = 0.30f; history_note_change();
			history_commit_pending();
			if (s_undoStack.size() != before + 1) return fail("debounced burst undo count", (int)s_undoStack.size(), (int)before + 1);
			history_undo();
			RGBModifier *r3 = dynamic_cast<RGBModifier*>(gModifierRoot);
			if (!r3 || fabs(r3->mR - 0.75f) > 1e-4f) return fail("mR after burst undo", r3 ? (int)(r3->mR * 1000) : -1, 750);
			fprintf(stderr, "PASS history: undo/redo and debounced burst ok\n");
			return 0;
		}
	}

	// Hidden GUI smoke mode (--ui-smoke [--ui-smoke-frames N]): open the window,
	// move a synthetic cursor across the viewport, run N frames and fail on
	// ImGui ID conflicts. Used by CTest (skipped on headless systems).
	bool uiSmoke = false;
	int uiSmokeFrames = 40;
	for (int ai = 1; ai < aParamc; ai++)
	{
		if (aParams[ai] && strcmp(aParams[ai], "--ui-smoke") == 0)
			uiSmoke = true;
		else if (aParams[ai] && strcmp(aParams[ai], "--ui-smoke-frames") == 0 && ai + 1 < aParamc)
			uiSmokeFrames = atoi(aParams[++ai]);
	}
	int uiSmokeIdConflicts = 0;
	int uiSmokeFrame = 0;

	SDL_Window *window = 0;
	SDL_GLContext glcontext = 0;
	ImVec4 clear_color(114, 144, 154, 255);

	// Setup SDL (GUI mode only)
	if (SDL_Init(SDL_INIT_EVERYTHING) != 0)
	{
		printf("Error: %s\n", SDL_GetError());
		return -1;
	}

		// Setup window
		SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
		SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
		SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
		SDL_DisplayMode current;
		SDL_GetCurrentDisplayMode(0, &current);
		window = SDL_CreateWindow("Image Spectrumizer " VERSION " - https://github.com/nodeus/img2spec_video", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,     1600, 800,
    SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN);
		glcontext = SDL_GL_CreateContext(window);
		SDL_VERSION(&wminfo.version);
		SDL_GetWindowWMInfo(window, &wminfo);
		// Setup ImGui binding (SDL2 + OpenGL2 fixed pipeline, docking branch)
		IMGUI_CHECKVERSION();
		ImGui::CreateContext();
		ImGuiIO& io = ImGui::GetIO();
		static std::string s_iniPath = platform::path_join(
			gUserConfigDir[0] ? gUserConfigDir : gStartupCwd, "imgui.ini");
		io.IniFilename = s_iniPath.c_str();
		io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
		apply_ui_style();
		ImGui_ImplSDL2_InitForOpenGL(window, glcontext);
		ImGui_ImplOpenGL2_Init();

	glGenTextures(1, &gTextureOrig);
	glBindTexture(GL_TEXTURE_2D, gTextureOrig);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1024, 512, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLvoid*)0);
	glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
	glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

	glGenTextures(1, &gTextureProc);
	glBindTexture(GL_TEXTURE_2D, gTextureProc);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1024, 512, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLvoid*)0);
	glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
	glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

	glGenTextures(1, &gTextureSpec);
	glBindTexture(GL_TEXTURE_2D, gTextureSpec);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1024, 512, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLvoid*)0);
	glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
	glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

	glGenTextures(1, &gTextureAttr);
	glBindTexture(GL_TEXTURE_2D, gTextureAttr);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1024, 512, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLvoid*)0);
	glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
	glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

	glGenTextures(1, &gTextureAttr2);
	glBindTexture(GL_TEXTURE_2D, gTextureAttr2);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1024, 512, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLvoid*)0);
	glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
	glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

	glGenTextures(1, &gTextureBitm);
	glBindTexture(GL_TEXTURE_2D, gTextureBitm);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1024, 512, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLvoid*)0);
	glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
	glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	gGlTextureReady = true;

	bool done = false;
	if (!gSourceImageName)
		generateimg();
	SDL_ShowWindow(window);

    // Main loop
    while (!done)
    {
		ImVec2 picsize((float)gDevice->mXRes, (float)gDevice->mYRes);
		
		SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            ImGui_ImplSDL2_ProcessEvent(&event);
            if (event.type == SDL_QUIT)
            {
                cancel_video_export();
                if (s_workspaceDirty)
                    s_quitRequested = true;
                else
                    done = true;
            }
            if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)
                gVideoPlaying = false;
        }

        ImGui_ImplOpenGL2_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        if (uiSmoke)
        {
            ImGuiIO& sio = ImGui::GetIO();
            const int cols = 16, rows = 10;
            int cell = uiSmokeFrame;
            float fx = sio.DisplaySize.x * ((float)(cell % cols) + 0.5f) / (float)cols;
            float fy = sio.DisplaySize.y * ((float)((cell / cols) % rows) + 0.5f) / (float)rows;
            sio.AddMousePosEvent(fx, fy);
        }
        ImGui::NewFrame();

        // Docking host covering the main viewport. Build a sensible default
        // layout on first run (no saved dockspace node yet) or on request.
        static ImGuiID s_dockSpaceId = 0;
        static bool s_dockLayoutPending = false;
        if (s_dockSpaceId == 0)
        {
            s_dockSpaceId = ImHashStr("img2spec_dockspace");
            if (ImGui::DockBuilderGetNode(s_dockSpaceId) == NULL)
                s_dockLayoutPending = true;
        }
        if (s_dockLayoutPending)
        {
            s_dockLayoutPending = false;
            build_default_dock_layout(s_dockSpaceId);
        }
        ImGui::DockSpaceOverViewport(s_dockSpaceId, ImGui::GetMainViewport(), ImGuiDockNodeFlags_None);

		// Undo/Redo keyboard shortcuts (Ctrl+Z, Ctrl+Y, Ctrl+Shift+Z).
		static bool s_histSkipNextNote = false;
		bool histReqUndo = false, histReqRedo = false;
		bool kfReqUndo = false, kfReqRedo = false;
		bool keyframeMode = (gVideoMode && gKeyframesLoaded);
		bool historyAvailable = !keyframeMode;
		{
			ImGuiIO& io = ImGui::GetIO();
			if (!io.WantTextInput && io.KeyCtrl && (historyAvailable || keyframeMode))
			{
				if (ImGui::IsKeyPressed(ImGuiKey_Z, false))
				{
					if (io.KeyShift) { if (keyframeMode) kfReqRedo = true; else histReqRedo = true; }
					else { if (keyframeMode) kfReqUndo = true; else histReqUndo = true; }
				}
				if (ImGui::IsKeyPressed(ImGuiKey_Y, false))
				{
					if (keyframeMode) kfReqRedo = true; else histReqRedo = true;
				}
			}
			if (!io.WantTextInput && io.KeyCtrl)
			{
				if (ImGui::IsKeyPressed(ImGuiKey_S, false)) saveworkspace();
				if (ImGui::IsKeyPressed(ImGuiKey_O, false)) loadworkspace();
				if (ImGui::IsKeyPressed(ImGuiKey_E, false) && gVideoMode)
				{
					export_set_default_filename();
					export_clamp_range();
					gWindowExport = true;
				}
			}
			if (gVideoMode && !io.WantTextInput && !io.KeyCtrl)
			{
				if (ImGui::IsKeyPressed(ImGuiKey_Space, false))
					gVideoPlaying = !gVideoPlaying;
				if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false))
					gVideoPendingFrame = std::max(0, gVideoCurrentFrame - 1);
				if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, false))
					gVideoPendingFrame = std::min(gVideoTotalFrames - 1, gVideoCurrentFrame + 1);
			}
		}

		if (ImGui::BeginMainMenuBar())
		{
			if (ImGui::BeginMenu("File"))
			{
				if (ImGui::MenuItem("Load image")) { loadimg(); }
				if (ImGui::MenuItem("Load video")) { const char *fn = openDialog("Load video",
					"All supported video\0*.mp4;*.avi;*.mkv;*.mov;*.webm;*.flv\0"
					"MP4 (*.mp4)\0*.mp4\0"
					"AVI (*.avi)\0*.avi\0"
					"MKV (*.mkv)\0*.mkv\0"
					"All Files (" ALL_FILES ")\0" ALL_FILES "\0\0");
					if (fn) load_video(fn); }
				if (ImGui::MenuItem("Reload changed image", 0, (bool*)&gOptTrackFile)) {};
				if (ImGui::MenuItem("Topmost window", 0, (bool*)&gOptTopmost)) { gDirty = 1; };
				ImGui::Separator();
				if (ImGui::MenuItem("Load workspace")) { loadworkspace(); }
				if (ImGui::MenuItem("Recover autosave"))
				{
					char ap[MAX_PATH];
					autosave_path(ap, sizeof(ap));
					FILE *af = fopen(ap, "rb");
					if (af) { fclose(af); loadworkspace(ap); }
				}
				ImGui::Separator();
				if (ImGui::MenuItem("Save workspace")) { saveworkspace(); }
				ImGui::Separator();
				if (ImGui::MenuItem("Load preset...")) { loadpreset(); }
				if (ImGui::MenuItem("Save preset...")) { savepreset(); }
				ImGui::Separator();
				if (ImGui::MenuItem("Export .png")) { savepng(); }
				if (ImGui::MenuItem("Export .scr (binary)")) { savescr(); }
				if (ImGui::MenuItem("Export .h")) { saveh(); }
				if (ImGui::MenuItem("Export .inc")) { saveinc(); }
				ImGui::Separator();
				if (ImGui::MenuItem("Export video...", 0, false, gVideoMode))
				{
					export_set_default_filename();
					export_clamp_range();
					gWindowExport = true;
				}
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Edit"))
			{
				int undoCount = (int)s_undoStack.size() + (s_histPending ? 1 : 0);
				if (keyframeMode)
				{
					if (ImGui::MenuItem("Undo keyframe", "Ctrl+Z", false, keyframe_can_undo())) kfReqUndo = true;
					if (ImGui::MenuItem("Redo keyframe", "Ctrl+Y", false, keyframe_can_redo())) kfReqRedo = true;
				}
				else
				{
					if (ImGui::MenuItem("Undo", "Ctrl+Z", false, undoCount > 0)) histReqUndo = true;
					if (ImGui::MenuItem("Redo", "Ctrl+Y", false, !s_redoStack.empty())) histReqRedo = true;
				}
				ImGui::Separator();
				if (keyframeMode)
				{
					// In keyframe mode Ctrl+Z/Y work on the keyframe table
					// (modifier stack undo is disabled, edits auto-capture).
				}
				else
					ImGui::Text("History: %d undo, %d redo", undoCount, (int)s_redoStack.size());
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Window"))
			{
				if (ImGui::MenuItem("Open all windows")) { gWindowAttribBitmap = true; gWindowHistograms = true; gWindowModifierPalette = true; gWindowZoomedOutput = true; gWindowZoomedModified = true; gWindowZoomedInput = true; gWindowOptions = true; }
				ImGui::Separator();
				if (ImGui::MenuItem("Attribute/bitmap", 0, &gWindowAttribBitmap)) {}
				if (ImGui::MenuItem("Histogram", 0, &gWindowHistograms)) {}
				if (ImGui::MenuItem("Cell inspector", 0, &gWindowCellInspector)) {}
				if (ImGui::MenuItem("Modifier palette", 0, &gWindowModifierPalette)) {}
				ImGui::Separator();
				if (ImGui::MenuItem("Zoomed output", 0, &gWindowZoomedOutput)) {}
				if (ImGui::MenuItem("Zoomed modified", 0, &gWindowZoomedModified)) {}
				if (ImGui::MenuItem("Zoomed input", 0, &gWindowZoomedInput)) {}
				ImGui::Separator();
				if (ImGui::MenuItem("Options", 0, &gWindowOptions)) {}
				if (ImGui::MenuItem("Keyframes", 0, &gWindowKeyframes)) {}
				ImGui::Separator();
				if (ImGui::MenuItem("Reset layout")) { s_dockLayoutPending = true; }
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Modifier"))
			{
				if (ImGui::MenuItem("Open modifier palette")) { gWindowModifierPalette = !gWindowModifierPalette; }
				ImGui::Separator();
				if (ImGui::MenuItem("Add Scale/Position modifier")) { addModifier(new ScalePosModifier); }
				ImGui::Separator();
				if (ImGui::MenuItem("Add RGB modifier")) { addModifier(new RGBModifier); }
				if (ImGui::MenuItem("Add HSV modifier")) { addModifier(new HSVModifier); }
				if (ImGui::MenuItem("Add YIQ modifier")) { addModifier(new YIQModifier); }
				if (ImGui::MenuItem("Add Contrast modifier")) { addModifier(new ContrastModifier); }
				ImGui::Separator();
				if (ImGui::MenuItem("Add Superblack modifier")) { addModifier(new SuperblackModifier); }
				if (ImGui::MenuItem("Add Curve modifier")) { addModifier(new CurveModifier); }
				if (ImGui::MenuItem("Add Blur modifier")) { addModifier(new BlurModifier); }
				if (ImGui::MenuItem("Add Edge modifier")) { addModifier(new EdgeModifier); }
				if (ImGui::MenuItem("Add Quantize modifier")) { addModifier(new QuantizeModifier); }
				if (ImGui::MenuItem("Add Min/max modifier")) { addModifier(new MinmaxModifier); }
				ImGui::Separator();
				if (ImGui::MenuItem("Add Noise modifier")) { addModifier(new NoiseModifier); }
			if (ImGui::MenuItem("Add Ordered Dither modifier")) { addModifier(new OrderedDitherModifier); }
			if (ImGui::MenuItem("Add Error Diffusion Dither modifier")) { addModifier(new ErrorDiffusionDitherModifier); }
			if (ImGui::MenuItem("Add Mono Dither modifier")) { addModifier(new MonoDitherModifier); }
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Device"))
			{
				if (ImGui::MenuItem("ZX Spectrum (16 colors)", 0, gDeviceId == 0, gDeviceId != 0)) { gDirty = 1; gDeviceId = 0; delete gDevice; gDevice = new ZXSpectrumDevice; }
				if (ImGui::MenuItem("ZX Spectrum 3x64 mode", 0, gDeviceId == 1, gDeviceId != 1)) { gDirty = 1; gDeviceId = 1; delete gDevice; gDevice = new ZX3x64Device; }
				if (ImGui::MenuItem("ZX Spectrum halftile mode", 0, gDeviceId == 2, gDeviceId != 2)) { gDirty = 1; gDeviceId = 2; delete gDevice; gDevice = new ZXHalfTileDevice; }
				ImGui::Separator();
				if (ImGui::MenuItem("C64 hires mode (experimental)", 0, gDeviceId == 3, gDeviceId != 3)) { gDirty = 1; gDeviceId = 3; delete gDevice; gDevice = new C64HiresDevice; }
				if (ImGui::MenuItem("C64 multicolor mode (experimental)", 0, gDeviceId == 4, gDeviceId != 4)) { gDirty = 1; gDeviceId = 4; delete gDevice; gDevice = new C64MulticolorDevice; }
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Help"))
			{
				if (ImGui::MenuItem("About")) { gWindowAbout = !gWindowAbout; }
				ImGui::Separator();
				if (ImGui::MenuItem("Show help")) { gWindowHelp= !gWindowHelp; }

				ImGui::EndMenu();
			}
			if (gSourceImageName)
			{
				if (ImGui::BeginMenu(gSourceImageName))
				{
					if (ImGui::MenuItem("Reload")) loadimg(gSourceImageName);
					ImGui::Separator();
					if (ImGui::MenuItem("Reload automatically", 0, (bool*)&gOptTrackFile)) {};

					ImGui::EndMenu();
				}
			}
			// Transient status message on the right side of the menu bar.
			if (gUiStatus[0] && (Sint32)(gUiStatusUntil - SDL_GetTicks()) > 0)
			{
				float tw = ImGui::CalcTextSize(gUiStatus).x;
				float avail = ImGui::GetWindowWidth() - ImGui::GetCursorPosX() - tw - 16.0f;
				if (avail > 0.0f)
				{
					ImGui::SameLine();
					ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail);
					ImVec4 col = (gUiStatusKind == 2) ? ImVec4(1.0f, 0.5f, 0.5f, 1.0f)
						: (gUiStatusKind == 3) ? ImVec4(0.6f, 1.0f, 0.65f, 1.0f)
						: ImVec4(0.85f, 0.85f, 0.85f, 1.0f);
					ImGui::TextColored(col, "%s", gUiStatus);
				}
			}
			ImGui::EndMainMenuBar();
		}

		if (histReqUndo)
			history_undo();
		else if (histReqRedo)
			history_redo();
		else if (kfReqUndo)
			keyframe_undo();
		else if (kfReqRedo)
			keyframe_redo();

		if (gWindowModifierPalette)
		{
			if (ImGui::Begin("Add Modifiers", &gWindowModifierPalette))
			{
				if (ImGui::Button("Scale/Position", ImVec2(-1, 0))) { addModifier(new ScalePosModifier); }
				ImGui::Separator();
				if (ImGui::Button("RGB", ImVec2(-1, 0))) { addModifier(new RGBModifier); }
				if (ImGui::Button("HSV", ImVec2(-1, 0))) { addModifier(new HSVModifier); }
				if (ImGui::Button("YIQ", ImVec2(-1, 0))) { addModifier(new YIQModifier); }
				if (ImGui::Button("Contrast", ImVec2(-1, 0))) { addModifier(new ContrastModifier); }
				ImGui::Separator();
				if (ImGui::Button("Superblack", ImVec2(-1, 0))) { addModifier(new SuperblackModifier); }
				if (ImGui::Button("Curve", ImVec2(-1, 0))) { addModifier(new CurveModifier); }
				if (ImGui::Button("Blur", ImVec2(-1, 0))) { addModifier(new BlurModifier); }
				if (ImGui::Button("Edge", ImVec2(-1, 0))) { addModifier(new EdgeModifier); }
				if (ImGui::Button("Quantize", ImVec2(-1, 0))) { addModifier(new QuantizeModifier); }
				if (ImGui::Button("Min/max", ImVec2(-1, 0))) { addModifier(new MinmaxModifier); }
				ImGui::Separator();
				if (ImGui::Button("Noise", ImVec2(-1, 0))) { addModifier(new NoiseModifier); }
				if (ImGui::Button("Ordered Dither", ImVec2(-1, 0))) { addModifier(new OrderedDitherModifier); }
			if (ImGui::Button("Error Diffusion Dither", ImVec2(-1, 0))) { addModifier(new ErrorDiffusionDitherModifier); }
			if (ImGui::Button("Mono Dither", ImVec2(-1, 0))) { addModifier(new MonoDitherModifier); }
			}
			ImGui::End();
		}


		if (gWindowAbout)
		{
			ImGui::SetNextWindowSize(ImVec2(420, 420));
			if (ImGui::Begin("About Image Spectrumizer " VERSION, &gWindowAbout))
			{
				ImGui::TextWrapped(
					"Image Spectrumizer " VERSION "\n"
					"\n"
					"Original by Jari Komppa, http://iki.fi/sol\n"
					"Sources: https://github.com/jarikomppa/img2spec\n"
					"\n"
					"Video mode, keyframes, CLI & pipe processing\n"
					"by nodeus, https://nodeus.ru\n"
					"Fork: https://github.com/nodeus/img2spec_video\n"
					"\n"
					"--- 8< --- 8< --- 8< ---\n"
					"\n");
				ImGui::TextWrapped(
					"zlib/libpng License (img2spec)\n"
					"Copyright(c) 2015-2016 Jari Komppa\n"
					"\n"
					"Permission is granted to anyone to use this software for any purpose, "
					"including commercial applications, and to alter it and redistribute it "
					"freely, subject to the following restrictions:\n"
					"1. The origin of this software must not be misrepresented.\n"
					"2. Altered source versions must be plainly marked as such.\n"
					"3. This notice may not be removed or altered.\n"
					"\n"
					"--- 8< --- 8< --- 8< ---\n"
					"\n");
				ImGui::TextWrapped(
					"MIT License (Dear ImGui)\n"
					"Copyright(c) 2014-2016 Omar Cornut and ImGui contributors\n"
					"https://github.com/ocornut/imgui\n"
					"\n"
					"MIT License (Parson)\n"
					"Copyright(c) 2012-2016 Krzysztof Gabis\n"
					"http://kgabis.github.com/parson/\n"
					"\n"
					"Public Domain (stb libraries)\n"
					"by Sean Barrett, https://github.com/nothings/stb\n"
					"\n"
					"zlib License (SDL2)\n"
					"https://www.libsdl.org/\n"
					"\n"
					"--- 8< --- 8< --- 8< ---\n"
					"\n");
				ImGui::TextWrapped(
					"This software is provided 'as-is', without any express or implied "
					"warranty. In no event will the authors be held liable for any damages "
					"arising from the use of this software.\n"
					);
			}
			ImGui::End();
		}

		if (gWindowHelp)
		{
			ImGui::SetNextWindowSize(ImVec2(520, 400));
			if (ImGui::Begin("Halp!", &gWindowHelp))
			{
				ImGui::TextWrapped(
					"Tips:\n"
					"----\n"
					"- The window can be resized.\n"
					"- Various helper windows can be opened from the window menu.\n"
					"- Don't hesitate to play with conversion options.\n"
					"\n"
					"Image workflow:\n"
					"---------------\n"
					"1. Load an image (file->load image)\n"
					"2. Add modifiers (modifiers->...)\n"
					"3. (optionally) open options (window->options) and change conversion options\n"
					"4. Tweak modifiers until result is acceptable\n"
					"5. Save result (file->save ...)\n"
					"\n"
					"Image editor interoperation\n"
					"--------------------------\n"
					"If you keep the image file open in image spectrumizer and the image editor of your "
					"choice (such as photoshop), image spectrumizer can detect when the file has changed "
					"and reloads the image automatically.\n"
					"\n"
					"File formats:\n"
					"------------\n"
					".scr is a binary format, basically memory dump of the spectrum screen.\n"
					".h is C array: const char myimagedata[]= { #include \"myimagedata.h\" };\n"
					".inc is assembler .db lines.\n"
					"\n"
					"Video mode:\n"
					"-----------\n"
					"1. Load a video file (file->load video) - MP4, MOV, AVI, etc.\n"
					"2. Use the timeline slider to scrub through frames\n"
					"3. Use play/pause and skip buttons for playback\n"
					"4. All modifiers apply to each video frame in real time\n"
					"5. Export video (window->export): encoder, quality, scale;\n"
					"   audio muxed in the same pass, input fps kept;\n"
					"   optional per-frame dumps to temp/scr + temp/png;\n"
					"   cleanup removes temp files\n"
					"\n"
					"Video keyframes:\n"
					"----------------\n"
					"Keyframes let you change modifier settings at specific frames.\n"
					"- Navigate to a frame, change modifiers -> keyframe auto-created\n"
					"- Use |<  <  >  >| buttons to jump between keyframes\n"
					"- Hold semantics: settings apply until the next keyframe\n"
					"- Enable Interpolate checkbox for smooth transitions between keyframes\n"
					"- Keyframes saved as <video>.keyframes.json next to the video file\n"
					"\n"
					"CLI & Pipe mode:\n"
					"----------------\n"
					"img2spec input.png workspace.isw -p output.png\n"
					"\n"
					"Flags: -p (PNG) -h (C header) -i (ASM include) -s (SCR)\n"
					"  --pipe --width W --height H  process raw frames via stdin/stdout\n"
					"  --interpolate                enable keyframe interpolation in pipe mode\n"
					"  --keys <file>                load keyframes for per-frame switching\n"
					"  --dump-scr <dir>             save each frame as raw dump (frameNNNNNN.ext)\n"
					"  --dump-png <dir>             save each frame as PNG (frameNNNNNN.png)\n"
					"  --batch-stdin                read batch jobs as JSON lines from stdin\n"
					"\n"
					"3x64 mode:\n"
					"----------\n"
					"Three sets of attributes are calculated and swapped every frame, creating\n"
					"approximately 3*64 colors. Flickers on emulators but works on CRTs.\n"
					"\n"
					"Halftile mode:\n"
					"--------------\n"
					"Display bitmap filled with half-filled tiles for super-low res,\n"
					"relatively high color mode.\n"
					"\n"
					"Dithering (libdither):\n"
					"----------------------\n"
					"- Error Diffusion: 19 kernels (Floyd-Steinberg ... Xot), direction,\n"
					"  jitter (sigma+seed), 10 color distance modes\n"
					"- Ordered: 43 matrices (Bayer ... Blue Noise, Variable, Gradient),\n"
					"  X/Y offsets, jitter, color distance\n"
					"- Mono Dither: 11 luminance families (Threshold ... Riemersma),\n"
					"  mask apply Modulate/Replace B/W + Invert\n"
					);
			}
			ImGui::End();
		}


		if (gWindowOptions)
		{
			if (ImGui::Begin("Options", &gWindowOptions))
			{
				int gDirtyPreOpt = gDirty;
				gDevice->options();
				if (gVideoMode && gKeyframesLoaded && !gKeyframeSuspendCapture
					&& gDirty == 1 && gDirtyPreOpt == 0)
				{
					keyframe_upsert(gVideoCurrentFrame);
				}
				ImGui::Separator();
				ImGui::SliderInt("Zoomed window zoom factor", &gOptZoom, 1, 8);
				ImGui::Combo("Zoomed window style", &gOptZoomStyle, "Normal\0Separated cells\0");
				ImGui::Separator();
				ImGui::Combo("Track changes to source image", &gOptTrackFile, "Do not track\0Reload when changed\0");
				if (ImGui::Combo("Keep window topmost", &gOptTopmost, "Normal window\0Topmost window\0")) gDirty = 1;
				{ bool t = (gOptAutosave != 0); if (ImGui::Checkbox("Autosave every 60 s", &t)) gOptAutosave = t ? 1 : 0; }
				if (ImGui::Combo("UI theme", &gOptTheme, "Classic\0Dark\0Light\0"))
					apply_ui_style();
				if (ImGui::SliderFloat("UI scale", &gOptUiScale, 0.75f, 2.0f, "%.2fx"))
					apply_ui_style();
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Scales fonts and UI spacing (HiDPI); 1.00x = default");
				if (ImGui::SliderInt("Video scrub frame skip", &gOptScrubSkip, 1, 8)) { if (gOptScrubSkip < 1) gOptScrubSkip = 1; }
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Refresh preview every N-th frame while dragging the timeline\n(1 = every frame, 3-4 = smoother on heavy modifier stacks)");
			}
			ImGui::End();
		}

		if (gWindowAttribBitmap)
		{
			if (ImGui::Begin("Attrib/bitmap", &gWindowAttribBitmap))
			{
				gDevice->attr_bitm();
			}
			ImGui::End();
		}

		if (gWindowZoomedOutput)
		{
			if (ImGui::Begin("Zoomed output", &gWindowZoomedOutput))
			{
				gDevice->zoomed(0);
			}
			ImGui::End();
		}

		if (gWindowZoomedModified)
		{
			if (ImGui::Begin("Zoomed modified", &gWindowZoomedModified))
			{
				gDevice->zoomed(1);
			}
			ImGui::End();
		}

		if (gWindowZoomedInput)
		{
			if (ImGui::Begin("Zoomed input", &gWindowZoomedInput))
			{
				gDevice->zoomed(2);
			}
			ImGui::End();
		}

		if (gWindowCellInspector)
		{
			if (ImGui::Begin("Cell inspector", &gWindowCellInspector))
			{
				char ibuf[512];
				ibuf[0] = 0;
				if (gDevice)
					gDevice->cell_inspect(gHoverCellX, gHoverCellY, gHoverView, ibuf, sizeof(ibuf));
				ImGui::TextUnformatted(ibuf);
			}
			ImGui::End();
		}

		if (gWindowHistograms)
		{
			if (ImGui::Begin("Histograms", &gWindowHistograms))
			{
				// Compute once per processed image; reuse while bitmaps are unchanged (2.5)
				if (!gHistCacheValid)
				{
					calc_histogram(gBitmapOrig);
					histogram_to_cache(gHistCacheOrigR, gHistCacheOrigG, gHistCacheOrigB);
					calc_histogram(gBitmapProc);
					histogram_to_cache(gHistCacheProcR, gHistCacheProcG, gHistCacheProcB);
					calc_histogram(gBitmapSpec);
					histogram_to_cache(gHistCacheSpecR, gHistCacheSpecG, gHistCacheSpecB);
					gHistCacheValid = true;
				}
				ImGui::PlotHistogram("###hist1", gHistCacheOrigR, 256, 0, 0, 0, 1024, ImVec2(256, 32)); ImGui::SameLine(); ImGui::Text(" "); ImGui::SameLine();
				ImGui::PlotHistogram("###hist2", gHistCacheOrigG, 256, 0, 0, 0, 1024, ImVec2(256, 32)); ImGui::SameLine(); ImGui::Text(" "); ImGui::SameLine();
				ImGui::PlotHistogram("###hist3", gHistCacheOrigB, 256, 0, 0, 0, 1024, ImVec2(256, 32));
				ImGui::PlotHistogram("###hist4", gHistCacheProcR, 256, 0, 0, 0, 1024, ImVec2(256, 32)); ImGui::SameLine(); ImGui::Text(" "); ImGui::SameLine();
				ImGui::PlotHistogram("###hist5", gHistCacheProcG, 256, 0, 0, 0, 1024, ImVec2(256, 32)); ImGui::SameLine(); ImGui::Text(" "); ImGui::SameLine();
				ImGui::PlotHistogram("###hist6", gHistCacheProcB, 256, 0, 0, 0, 1024, ImVec2(256, 32));
				ImGui::PlotHistogram("###hist7", gHistCacheSpecR, 256, 0, 0, 0, 1024, ImVec2(256, 32)); ImGui::SameLine(); ImGui::Text(" "); ImGui::SameLine();
				ImGui::PlotHistogram("###hist8", gHistCacheSpecG, 256, 0, 0, 0, 1024, ImVec2(256, 32)); ImGui::SameLine(); ImGui::Text(" "); ImGui::SameLine();
				ImGui::PlotHistogram("###hist9", gHistCacheSpecB, 256, 0, 0, 0, 1024, ImVec2(256, 32));
			}
			ImGui::End();
		}

		if (gWindowKeyframes)
		{
			if (ImGui::Begin("Keyframes", &gWindowKeyframes))
			{
				if (!gVideoMode)
					ImGui::TextDisabled("Load a video to edit keyframes");
				else
				{
					ImGui::Text("%d key%s, current frame %d", gKeyframeCount, gKeyframeCount == 1 ? "" : "s", gVideoCurrentFrame);
					bool liveDiffers = keyframe_live_differs_from_key(gVideoCurrentFrame);
					if (liveDiffers)
						ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "Live state differs from the keyframe at this frame");
					if (ImGui::Button("Add / Update"))
					{
						gKeyframeSuspendCapture = true;
						keyframe_upsert(gVideoCurrentFrame);
						gKeyframeSuspendCapture = false;
					}
					ImGui::SameLine();
					if (ImGui::Button("Delete"))
						keyframe_delete(gVideoCurrentFrame);
					ImGui::SameLine();
					if (ImGui::Button("Copy"))
					{
						for (int i = 0; i < gKeyframeCount; i++)
							if (gKeyframes[i].frame == gVideoCurrentFrame && gKeyframes[i].snapshot)
							{
								if (gKeyframeClipboard) json_value_free(gKeyframeClipboard);
								gKeyframeClipboard = json_value_deep_copy(gKeyframes[i].snapshot);
								break;
							}
					}
					ImGui::SameLine();
					if (ImGui::Button("Paste") && gKeyframeClipboard)
					{
						keyframe_set_snapshot(gVideoCurrentFrame, json_value_deep_copy(gKeyframeClipboard));
						gKeyframeSuspendCapture = true;
						keyframe_apply(gVideoCurrentFrame);
						gKeyframeSuspendCapture = false;
					}
					if (ImGui::Checkbox("Interpolate", &gOptInterpolateKeys))
					{
						gLastAppliedKeyframeIdx = -1;
						gLastInterpFrame = -1;
					}
					if (ImGui::Combo("Easing", &gOptKeyEase, "Linear\0Ease in-out\0"))
					{
						gLastAppliedKeyframeIdx = -1;
						gLastInterpFrame = -1;
					}
					if (ImGui::Button("Undo key") && keyframe_can_undo()) keyframe_undo();
					ImGui::SameLine();
					if (ImGui::Button("Redo key") && keyframe_can_redo()) keyframe_redo();
					ImGui::Separator();
					if (ImGui::BeginChild("##keylist", ImVec2(0, 0)))
					{
						for (int i = 0; i < gKeyframeCount; i++)
						{
							char lbl[96];
							int modCount = 0;
							JSON_Object *kroot = gKeyframes[i].snapshot ? json_value_get_object(gKeyframes[i].snapshot) : NULL;
							if (kroot)
							{
								char kpath[64];
								while (modCount < 32)
								{
									snprintf(kpath, sizeof(kpath), "Stack.Item[%d]", modCount);
									if (!json_object_dotget_object(kroot, kpath)) break;
									modCount++;
								}
							}
							snprintf(lbl, sizeof(lbl), "#%d  frame %d  mods=%d%s%s##kf%d", i, gKeyframes[i].frame, modCount,
								(gKeyframes[i].frame == gVideoCurrentFrame) ? "  (current)" : "",
								(gKeyframes[i].frame == gVideoCurrentFrame && liveDiffers) ? " *" : "", i);
							if (ImGui::Selectable(lbl, gKeyframes[i].frame == gVideoCurrentFrame, 0, ImVec2(0, 0)))
								gVideoPendingFrame = gKeyframes[i].frame;
						}
					}
					ImGui::EndChild();
				}
			}
			ImGui::End();
		}

		if (gWindowExport && gVideoMode)
		{
			if (ImGui::Begin("Export video", &gWindowExport))
			{
				// One-time ffmpeg/ffprobe availability check with manual recheck.
				static int s_exportToolsState = -1; // -1 unknown, 0 ok, 1 missing
				if (s_exportToolsState == -1)
				{
					platform::ProcessResult a = platform::run_capture({ "ffmpeg", "-version" });
					platform::ProcessResult b = platform::run_capture({ "ffprobe", "-version" });
					s_exportToolsState = (a.started && a.exit_code == 0 && b.started && b.exit_code == 0) ? 0 : 1;
				}
				if (s_exportToolsState == 0)
					ImGui::TextColored(ImVec4(0.45f, 0.9f, 0.55f, 1.0f), "ffmpeg / ffprobe: OK");
				else
				{
					ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "ffmpeg / ffprobe not found in PATH");
					ImGui::SameLine();
					if (ImGui::Button("Recheck")) s_exportToolsState = -1;
				}
				ImGuiInputTextFlags flags = gVideoExportActive ? ImGuiInputTextFlags_ReadOnly : 0;
				{
					static int s_exportPreset = 0;
					if (gVideoExportActive) ImGui::BeginDisabled();
					if (ImGui::Combo("Preset", &s_exportPreset,
						"Custom\0MP4 x1 CRF20\0MP4 x4 CRF17\0MKV x2 CRF18\0GIF x2\0"))
					{
						switch (s_exportPreset)
						{
						case 1: gOptExportFormat = 0; gOptExportEncoder = 2; gOptExportQuality = 20; gOptExportScale = 1; break;
						case 2: gOptExportFormat = 0; gOptExportEncoder = 2; gOptExportQuality = 17; gOptExportScale = 4; break;
						case 3: gOptExportFormat = 1; gOptExportEncoder = 2; gOptExportQuality = 18; gOptExportScale = 2; break;
						case 4: gOptExportFormat = 2; gOptExportScale = 2; break;
						default: break;
						}
						char *dot = strrchr(gOptExportFilename, '.');
						if (dot) *dot = 0;
						strcat(gOptExportFilename, ".");
						strcat(gOptExportFilename, export_format_ext());
					}
					if (gVideoExportActive) ImGui::EndDisabled();
				}
				ImGui::InputText("Output file", gOptExportFilename, 1024, flags);
				int maxFrame = (gVideoTotalFrames > 1) ? (gVideoTotalFrames - 1) : 0;
				if (!gVideoExportActive && ImGui::Combo("Format", &gOptExportFormat,
					"mp4\0mkv\0gif\0"))
				{
					// Keep the filename extension in sync with the format
					char *dot = strrchr(gOptExportFilename, '.');
					if (dot) *dot = 0;
					strcat(gOptExportFilename, ".");
					strcat(gOptExportFilename, export_format_ext());
				}
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("mp4/mkv: video + audio (AAC)\ngif: palettegen+paletteuse, no audio");
				bool isGif = (gOptExportFormat == 2);
				if (!isGif)
				{
					ImGui::Combo("Encoder", &gOptExportEncoder,
						"NVIDIA NVENC\0AMD AMF\0CPU x264\0");
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("NVENC/AMF require a matching GPU and ffmpeg encoder;\nCPU x264 works everywhere");
					ImGui::SliderInt("Quality (CRF/QP)", &gOptExportQuality, 0, 51);
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("Lower = better quality and larger file (CRF/QP 0..51)");
				}
				ImGui::SliderInt("Scale", &gOptExportScale, 1, 32);
				ImGui::InputText("Extra ffmpeg params", gOptExportExtraParams, 1024);
				ImGui::Combo("ffmpeg loglevel", &gOptExportLoglevel,
					"info\0error\0warning\0verbose\0debug\0");
				ImGui::Separator();
				ImGui::Text("Export range:");
				if (!gVideoExportActive)
				{
					export_clamp_range();
					if (ImGui::SliderInt("In", &gVideoExportIn, 0, maxFrame, "Frame %.0f"))
					{
						if (gVideoExportIn > gVideoExportOut) gVideoExportOut = gVideoExportIn;
					}
					ImGui::SameLine();
					ImGui::PushItemWidth(90);
					if (ImGui::InputInt("##in_frame", &gVideoExportIn, 1, 10))
					{
						if (gVideoExportIn < 0) gVideoExportIn = 0;
						if (gVideoExportIn > maxFrame) gVideoExportIn = maxFrame;
						if (gVideoExportIn > gVideoExportOut) gVideoExportOut = gVideoExportIn;
						gVideoCurrentFrame = gVideoExportIn;
						gVideoPendingFrame = gVideoExportIn;
					}
					ImGui::PopItemWidth();
					if (ImGui::SliderInt("Out", &gVideoExportOut, 0, maxFrame, "Frame %.0f"))
					{
						if (gVideoExportOut < gVideoExportIn) gVideoExportIn = gVideoExportOut;
					}
					ImGui::SameLine();
					ImGui::PushItemWidth(90);
					if (ImGui::InputInt("##out_frame", &gVideoExportOut, 1, 10))
					{
						if (gVideoExportOut < 0) gVideoExportOut = 0;
						if (gVideoExportOut > maxFrame) gVideoExportOut = maxFrame;
						if (gVideoExportOut < gVideoExportIn) gVideoExportIn = gVideoExportOut;
						gVideoCurrentFrame = gVideoExportOut;
						gVideoPendingFrame = gVideoExportOut;
					}
					ImGui::PopItemWidth();
					if (ImGui::Button("Set In to current"))
					{
						gVideoExportIn = gVideoCurrentFrame;
						if (gVideoExportIn > gVideoExportOut) gVideoExportOut = gVideoExportIn;
					}
					ImGui::SameLine();
					if (ImGui::Button("Set Out to current"))
					{
						gVideoExportOut = gVideoCurrentFrame;
						if (gVideoExportOut < gVideoExportIn) gVideoExportIn = gVideoExportOut;
					}
					ImGui::SameLine();
					if (ImGui::Button("Full range"))
					{
						gVideoExportIn = 0;
						gVideoExportOut = maxFrame;
					}
				}
				{
					double inSec = (gVideoFps > 0.0) ? (double)gVideoExportIn / gVideoFps : 0.0;
					double outSec = (gVideoFps > 0.0) ? (double)gVideoExportOut / gVideoFps : 0.0;
					ImGui::Text("Range: %02d:%02d (f%d) .. %02d:%02d (f%d), %.1f sec",
						(int)inSec / 60, (int)inSec % 60, gVideoExportIn,
						(int)outSec / 60, (int)outSec % 60, gVideoExportOut,
						outSec - inSec);
					int frames = (gVideoExportOut >= gVideoExportIn) ? (gVideoExportOut - gVideoExportIn + 1) : 0;
					int outW = gDevice->mXRes * gOptExportScale;
					int outH = gDevice->mYRes * gOptExportScale;
					if (gLastProcessMs > 0.0f && frames > 0)
						ImGui::Text("Output: %dx%d, %d frames; processing ~ %.1f s (last frame %.1f ms)", outW, outH,
							frames, frames * gLastProcessMs / 1000.0f, gLastProcessMs);
					else
						ImGui::Text("Output: %dx%d, %d frames", outW, outH, frames);
					if (frames > 0 && gVideoFps > 0.0 && !isGif)
					{
						double dur = (double)frames / gVideoFps;
						double bpp = 0.30 * pow(0.88, (double)gOptExportQuality - 20.0);
						if (bpp < 0.01) bpp = 0.01;
						double mb = (double)outW * outH * gVideoFps * bpp * dur / 8.0 / (1024.0 * 1024.0);
						ImGui::TextDisabled("Rough size: ~ %.1f MB (CRF/QP heuristic, no audio)", mb);
					}
				}
				ImGui::Separator();
				ImGui::Checkbox("Cleanup temporary files", &gOptExportCleanup);
				ImGui::Checkbox("Save per-frame device dump to temp/scr", &gOptExportDumpScr);
				ImGui::Checkbox("Save per-frame .png to temp/png", &gOptExportDumpPng);
				const char *encoders[] = {"NVENC", "AMF", "x264"};
				const char *formats[] = {"mp4", "mkv", "gif"};
				if (isGif)
					ImGui::Text("Settings: %s | x%d | %g fps",
						formats[gOptExportFormat],
						gOptExportScale, gVideoFps);
				else
					ImGui::Text("Settings: %s | %s | x%d | Q%d | %g fps",
						formats[gOptExportFormat],
						encoders[gOptExportEncoder],
						gOptExportScale, gOptExportQuality, gVideoFps);

				if (gVideoExportActive)
				{
					float p = gVideoExportProgress;
					if (p < 0.0f) p = 0.0f;
					if (p > 1.0f) p = 1.0f;
					int pct = (int)(p * 100.0f);
					float barW = ImGui::GetContentRegionAvail().x;
					if (barW < 50.0f) barW = 50.0f;
					ImGui::ProgressBar(p, ImVec2(barW, 18.0f));
					// Elapsed + ETA from export start ticks
					Uint32 elapsedMs = 0;
					if (gExportStartTicks != 0)
					{
						Uint32 now = SDL_GetTicks();
						elapsedMs = (now >= gExportStartTicks) ? (now - gExportStartTicks) : 0;
					}
					int elS = (int)(elapsedMs / 1000);
					if (p > 0.005f)
					{
						int etaS = (int)((double)elapsedMs / (double)p / 1000.0 + 0.5) - elS;
						if (etaS < 0) etaS = 0;
						ImGui::Text("Progress: %d%% — elapsed %02d:%02d, ETA %02d:%02d",
							pct, elS / 60, elS % 60, etaS / 60, etaS % 60);
					}
					else
						ImGui::Text("Progress: %d%% — elapsed %02d:%02d", pct, elS / 60, elS % 60);
					if (ImGui::Button("Cancel"))
						cancel_video_export();
				}
				else
				{
					if (ImGui::Button("Start export"))
					{
						start_video_export();
					}
					ImGui::SameLine();
					if (ImGui::Button("Add to queue"))
					{
						ExportQueueJob job;
						_snprintf(job.filename, sizeof(job.filename), "%s", gOptExportFilename);
						job.format = gOptExportFormat;
						job.encoder = gOptExportEncoder;
						job.quality = gOptExportQuality;
						job.scale = gOptExportScale;
						job.in = gVideoExportIn;
						job.out = gVideoExportOut;
						gExportQueue.push_back(job);
						ui_status_set(1, "Added to export queue (%d jobs)", (int)gExportQueue.size());
					}
					ImGui::SameLine();
					if (ImGui::Button("Start queue") && !gExportQueue.empty())
					{
						gExportQueueRunning = true;
						ExportQueueJob job = gExportQueue.front();
						gExportQueue.erase(gExportQueue.begin());
						export_apply_job(job);
						export_clamp_range();
						start_video_export();
					}
					ImGui::SameLine();
					if (ImGui::Button("Clear queue")) gExportQueue.clear();
					if (!gExportQueue.empty())
						ImGui::Text("Queued: %d job(s)", (int)gExportQueue.size());
					if (gVideoExportStatus[0])
					{
						ImVec4 col = (gVideoExportStatusKind == 2)
							? ImVec4(1.0f, 0.45f, 0.45f, 1.0f)
							: (gVideoExportStatusKind == 1)
								? ImVec4(0.45f, 0.90f, 0.55f, 1.0f)
								: ImVec4(0.80f, 0.80f, 0.80f, 1.0f);
						ImGui::TextColored(col, "%s", gVideoExportStatus);
					}
				}
			}
			ImGui::End();
		}
		
		ImGui::Begin("Image");

		// Preview mode selector (M5/P1): tab-styled buttons, persisted in Config.
		{
			ImGui::PushID("preview_modes");
			const char *previewModes[] = { "All", "Original", "Modified", "Result", "A/B" };
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 5.0f));
			ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.26f, 0.45f, 0.78f, 1.0f));
			ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.32f, 0.52f, 0.85f, 1.0f));
			for (int pi = 0; pi < 5; pi++)
			{
				if (pi) ImGui::SameLine();
				if (ImGui::Selectable(previewModes[pi], gOptPreviewMode == pi, 0,
					ImVec2(ImGui::CalcTextSize(previewModes[pi]).x + 20.0f, 0.0f)))
					gOptPreviewMode = pi;
			}
			ImGui::PopStyleColor(2);
			ImGui::PopStyleVar();
			ImGui::PopID();
		}
		if (gOptPreviewMode < 0 || gOptPreviewMode > 4) gOptPreviewMode = 0;
		bool splitView = (gOptPreviewMode == 4);
		bool showOrig = !splitView && ((gOptPreviewMode == 0) ? (gOptShowOriginal != 0) : (gOptPreviewMode == 1));
		bool showMod = !splitView && ((gOptPreviewMode == 0) ? (gOptShowModified != 0) : (gOptPreviewMode == 2));
		bool showRes = !splitView && ((gOptPreviewMode == 0) ? (gOptShowResult != 0) : (gOptPreviewMode == 3));

		if (splitView)
		{
			ImVec2 p0 = ImGui::GetCursorScreenPos();
			ImVec2 sz((float)gDevice->mXRes, (float)gDevice->mYRes);
			ImGui::InvisibleButton("##split_ab", sz);
			if (ImGui::IsItemActive() && ImGui::IsMouseDown(0))
			{
				ImVec2 mp = ImGui::GetMousePos();
				gOptSplitPos = (mp.x - p0.x) / sz.x;
				if (gOptSplitPos < 0.0f) gOptSplitPos = 0.0f;
				if (gOptSplitPos > 1.0f) gOptSplitPos = 1.0f;
			}
			float x = p0.x + sz.x * gOptSplitPos;
			ImDrawList *dl = ImGui::GetWindowDrawList();
			ImVec2 uv1((float)gDevice->mXRes / 1024.0f, (float)gDevice->mYRes / 512.0f);
			ImVec2 p1(p0.x + sz.x, p0.y + sz.y);
			dl->AddImage((ImTextureID)gTextureSpec, p0, p1, ImVec2(0, 0), uv1);
			dl->PushClipRect(p0, ImVec2(x, p1.y), true);
			dl->AddImage((ImTextureID)gTextureOrig, p0, p1, ImVec2(0, 0), uv1);
			dl->PopClipRect();
			dl->AddLine(ImVec2(x, p0.y), ImVec2(x, p1.y), 0xFFFFFF40, 2.0f);
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("A/B split: left = Original, right = Result\\nDrag to move the divider");
		}

		if (showOrig)
		{
			ImVec2 tex_screen_pos = ImGui::GetCursorScreenPos();
			ImGui::Image((ImTextureID)gTextureOrig, picsize, ImVec2(0, 0), ImVec2(gDevice->mXRes / 1024.0f, gDevice->mYRes / 512.0f));
			if (ImGui::IsItemHovered())
			{
				update_hover_cell_from_item(2);
				ImGui::BeginTooltip();
				float focus_sz = 32.0f;
				float focus_x = ImGui::GetMousePos().x - tex_screen_pos.x - focus_sz * 0.5f; if (focus_x < 0.0f) focus_x = 0.0f; else if (focus_x > gDevice->mXRes - focus_sz) focus_x = gDevice->mXRes - focus_sz;
				float focus_y = ImGui::GetMousePos().y - tex_screen_pos.y - focus_sz * 0.5f; if (focus_y < 0.0f) focus_y = 0.0f; else if (focus_y > gDevice->mYRes - focus_sz) focus_y = gDevice->mYRes - focus_sz;
				ImVec2 uv0 = ImVec2((focus_x) / 1024.0f, (focus_y) / 512.0f);
				ImVec2 uv1 = ImVec2((focus_x + focus_sz) / 1024.0f, (focus_y + focus_sz) / 512.0f);
				ImGui::ImageWithBg((ImTextureID)gTextureOrig, ImVec2(128, 128), uv0, uv1, ImColor(255, 255, 255, 255), ImColor(255, 255, 255, 128));
				ImGui::EndTooltip();
			}
			if (showMod || showRes) { ImGui::SameLine(); ImGui::Text(" "); ImGui::SameLine(); }
		}

		if (showMod)
		{
			ImVec2 tex_screen_pos = ImGui::GetCursorScreenPos();
			ImGui::Image((ImTextureID)gTextureProc, picsize, ImVec2(0, 0), ImVec2(gDevice->mXRes / 1024.0f, gDevice->mYRes / 512.0f));
			if (ImGui::IsItemHovered())
			{
				update_hover_cell_from_item(1);
				ImGui::BeginTooltip();
				float focus_sz = 32.0f;
				float focus_x = ImGui::GetMousePos().x - tex_screen_pos.x - focus_sz * 0.5f; if (focus_x < 0.0f) focus_x = 0.0f; else if (focus_x > gDevice->mXRes - focus_sz) focus_x = gDevice->mXRes - focus_sz;
				float focus_y = ImGui::GetMousePos().y - tex_screen_pos.y - focus_sz * 0.5f; if (focus_y < 0.0f) focus_y = 0.0f; else if (focus_y > gDevice->mYRes - focus_sz) focus_y = gDevice->mYRes - focus_sz;
				ImVec2 uv0 = ImVec2((focus_x) / 1024.0f, (focus_y) / 512.0f);
				ImVec2 uv1 = ImVec2((focus_x + focus_sz) / 1024.0f, (focus_y + focus_sz) / 512.0f);
				ImGui::ImageWithBg((ImTextureID)gTextureProc, ImVec2(128, 128), uv0, uv1, ImColor(255, 255, 255, 255), ImColor(255, 255, 255, 128));
				ImGui::EndTooltip();
			}
			if (showRes) { ImGui::SameLine(); ImGui::Text(" "); ImGui::SameLine(); }
		}

		if (showRes)
		{
			ImVec2 tex_screen_pos = ImGui::GetCursorScreenPos();
			ImGui::Image((ImTextureID)gTextureSpec, picsize, ImVec2(0, 0), ImVec2(gDevice->mXRes / 1024.0f, gDevice->mYRes / 512.0f));
			if (ImGui::IsItemHovered())
			{
				update_hover_cell_from_item(0);
				ImGui::BeginTooltip();
				float focus_sz = 32.0f;
				float focus_x = ImGui::GetMousePos().x - tex_screen_pos.x - focus_sz * 0.5f; if (focus_x < 0.0f) focus_x = 0.0f; else if (focus_x > gDevice->mXRes - focus_sz) focus_x = gDevice->mXRes - focus_sz;
				float focus_y = ImGui::GetMousePos().y - tex_screen_pos.y - focus_sz * 0.5f; if (focus_y < 0.0f) focus_y = 0.0f; else if (focus_y > gDevice->mYRes - focus_sz) focus_y = gDevice->mYRes - focus_sz;
				ImVec2 uv0 = ImVec2((focus_x) / 1024.0f, (focus_y) / 512.0f);
				ImVec2 uv1 = ImVec2((focus_x + focus_sz) / 1024.0f, (focus_y + focus_sz) / 512.0f);
				ImGui::ImageWithBg((ImTextureID)gTextureSpec, ImVec2(128, 128), uv0, uv1, ImColor(255, 255, 255, 255), ImColor(255, 255, 255, 128));
				ImGui::EndTooltip();
			}



		}

		if (gOptPreviewMode == 0)
		{
			ImGui::PushID("preview_visible");
			ImGui::Checkbox("Original", &gOptShowOriginal); ImGui::SameLine();
			ImGui::Checkbox("Modified", &gOptShowModified); ImGui::SameLine();
			ImGui::Checkbox("Result", &gOptShowResult);
			ImGui::PopID();
		}

		if (gVideoMode)
		{
			ImGui::Separator();

			// Double-height timeline: grow FramePadding so the slider is 2x tall
			// (frame height = text height + vertical padding on both sides)
			float tlFrameH = ImGui::GetTextLineHeight() + ImGui::GetStyle().FramePadding.y * 2.0f;
			float tlPadY = ImGui::GetStyle().FramePadding.y + tlFrameH * 0.5f;
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, tlPadY));
			{
				static int s_scrubCounter = 0;
				int skip = (gOptScrubSkip < 1) ? 1 : gOptScrubSkip;
				if (ImGui::SliderInt("##timeline", &gVideoCurrentFrame, 0,
					(gVideoTotalFrames > 1) ? (gVideoTotalFrames - 1) : 1,
					"Frame %.0f"))
				{
					if (skip <= 1 || (s_scrubCounter % skip) == 0)
						gVideoPendingFrame = gVideoCurrentFrame;
					s_scrubCounter++;
				}
				if (ImGui::IsItemDeactivatedAfterEdit())
					gVideoPendingFrame = gVideoCurrentFrame;
				if (!ImGui::IsItemActive())
					s_scrubCounter = 0;
			}
			ImGui::PopStyleVar();

		// Shade timeline parts outside the export range + keyframe markers.
		// The slider rect is saved for the draggable In/Out handles below.
		ImVec2 tlMin, tlMax;
		{
			export_clamp_range();
			ImDrawList *drawList = ImGui::GetWindowDrawList();
			tlMin = ImGui::GetItemRectMin();
			tlMax = ImGui::GetItemRectMax();
			ImVec2 sliderMin = tlMin;
			ImVec2 sliderMax = tlMax;
			float sliderWidth = sliderMax.x - sliderMin.x;
			float midY = (sliderMin.y + sliderMax.y) * 0.5f;

			if (gVideoTotalFrames > 1)
			{
				float tIn = (float)gVideoExportIn / (float)(gVideoTotalFrames - 1);
				float tOut = (float)gVideoExportOut / (float)(gVideoTotalFrames - 1);
				float xIn = sliderMin.x + tIn * sliderWidth;
				float xOut = sliderMin.x + tOut * sliderWidth;
				// Dimmed regions that will NOT be exported
				if (xIn > sliderMin.x)
					drawList->AddRectFilled(ImVec2(sliderMin.x, sliderMin.y), ImVec2(xIn, sliderMax.y), 0x99000000, 0.0f);
				if (xOut < sliderMax.x)
					drawList->AddRectFilled(ImVec2(xOut, sliderMin.y), ImVec2(sliderMax.x, sliderMax.y), 0x99000000, 0.0f);
				// Range edge guide lines through the full bar height
				drawList->AddLine(ImVec2(xIn, sliderMin.y), ImVec2(xIn, sliderMax.y), 0xFF3CD43C, 2.0f);
				drawList->AddLine(ImVec2(xOut, sliderMin.y), ImVec2(xOut, sliderMax.y), 0xFF3C78DC, 2.0f);
				// In marker (green triangle up), Out marker (blue triangle down)
				drawList->AddTriangleFilled(ImVec2(xIn - 8, sliderMax.y + 2), ImVec2(xIn + 8, sliderMax.y + 2), ImVec2(xIn, sliderMax.y - 9), 0xFF3CD43C);
				drawList->AddTriangleFilled(ImVec2(xOut - 8, sliderMin.y - 2), ImVec2(xOut + 8, sliderMin.y - 2), ImVec2(xOut, sliderMin.y + 9), 0xFF3C78DC);
			}

				if (gKeyframesLoaded && gKeyframeCount > 0)
				{
					for (int i = 0; i < gKeyframeCount; i++)
					{
						float t = (gVideoTotalFrames > 1)
							? (float)gKeyframes[i].frame / (float)(gVideoTotalFrames - 1)
							: 0.0f;
						float x = sliderMin.x + t * sliderWidth;
						// Red diamond marker
						ImVec2 center(x, midY);
					ImVec2 p1(center.x, center.y - 5);
					ImVec2 p2(center.x + 4, center.y);
					ImVec2 p3(center.x, center.y + 5);
					ImVec2 p4(center.x - 4, center.y);
					ImVec2 pts[4] = { p1, p2, p3, p4 };
					drawList->AddConvexPolyFilled(pts, 4, 0xDC3C3CFF, true);
					}
				}
			}

			ImGui::SameLine();
			if (ImGui::Button("|<")) gVideoPendingFrame = 0;
			ImGui::SameLine();
			if (ImGui::Button("<"))
				gVideoPendingFrame = std::max(0, gVideoCurrentFrame - 1);
			ImGui::SameLine();
			if (ImGui::Button("-10"))
				gVideoPendingFrame = std::max(0, gVideoCurrentFrame - 10);
			ImGui::SameLine();
			if (ImGui::Button("+10"))
				gVideoPendingFrame = std::min(gVideoTotalFrames - 1, gVideoCurrentFrame + 10);
			ImGui::SameLine();
			if (ImGui::Button(">"))
				gVideoPendingFrame = std::min(gVideoTotalFrames - 1, gVideoCurrentFrame + 1);
			ImGui::SameLine();
			if (ImGui::Button(">|"))
				gVideoPendingFrame = gVideoTotalFrames - 1;
			ImGui::SameLine();
			if (ImGui::Button("In"))
				gVideoPendingFrame = gVideoExportIn;
			ImGui::SameLine();
			if (ImGui::Button("Out"))
				gVideoPendingFrame = gVideoExportOut;
			ImGui::SameLine();
			if (ImGui::Button(gVideoPlaying ? "||##play" : ">##play"))
				gVideoPlaying = !gVideoPlaying;
			ImGui::SameLine();
			ImGui::Checkbox("Loop", &gOptVideoLoop);
			ImGui::SameLine();

			int sec = (int)(gVideoCurrentFrame / gVideoFps);
			int totalSec = (int)(gVideoDuration);
			ImGui::Text("%02d:%02d / %02d:%02d (%.0f fps)",
				sec / 60, sec % 60,
				totalSec / 60, totalSec % 60,
				gVideoFps);
			if (ImGui::IsItemHovered() && gLastProcessMs > 0.0f)
				ImGui::SetTooltip("Last processing time: %.1f ms", gLastProcessMs);
			if (gVideoRequestInFlight)
			{
				ImGui::SameLine();
				ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "loading...");
			}


			// Export range markers are dragged with RMB (right mouse button):
			// grab the marker's triangle/column and move it, LMB keeps scrubbing
			// the current frame everywhere. No widgets are submitted here
			// (InvisibleButton would steal LMB from the slider), only manual
			// hit-testing against the saved timeline rect.
			if (gVideoTotalFrames > 1)
			{
				float sliderWidth = tlMax.x - tlMin.x;
				float xIn = tlMin.x + (float)gVideoExportIn / (float)(gVideoTotalFrames - 1) * sliderWidth;
				float xOut = tlMin.x + (float)gVideoExportOut / (float)(gVideoTotalFrames - 1) * sliderWidth;
				float grabR = 9.0f;
				ImVec2 mpos = ImGui::GetMousePos();
				// Hit zone covers the full bar height plus the triangles
				// (In triangle below, Out triangle above the bar).
				bool inRow = (mpos.y >= tlMin.y - 12.0f && mpos.y <= tlMax.y + 12.0f);
				float din = mpos.x - xIn; if (din < 0) din = -din;
				float dout = mpos.x - xOut; if (dout < 0) dout = -dout;
				int hovSide = 0;  // 1=In, 2=Out hovered this frame
				if (inRow && ImGui::IsWindowHovered())
				{
					bool inHit = (din <= grabR);
					bool outHit = (dout <= grabR);
					if (inHit && outHit)
						// Markers coincide: pick by half relative to center
						hovSide = (mpos.x < (xIn + xOut) * 0.5f) ? 1 : 2;
					else if (inHit)
						hovSide = 1;
					else if (outHit)
						hovSide = 2;
				}
				if (hovSide != 0 && gTimelineDragSide == 0)
				{
					ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
					if (hovSide == 1)
					{
						int inS = (int)((double)gVideoExportIn / gVideoFps);
						ImGui::SetTooltip("In: f%d %02d:%02d (RMB-drag)", gVideoExportIn, inS / 60, inS % 60);
					}
					else
					{
						int outS = (int)((double)gVideoExportOut / gVideoFps);
						ImGui::SetTooltip("Out: f%d %02d:%02d (RMB-drag)", gVideoExportOut, outS / 60, outS % 60);
					}
				}
				if (gTimelineDragSide == 0)
				{
					if (hovSide != 0 && ImGui::IsMouseClicked(1))
						gTimelineDragSide = hovSide;
				}
				else
				{
					if (ImGui::IsMouseDown(1))
					{
						int f = (int)((mpos.x - tlMin.x) / sliderWidth * (float)(gVideoTotalFrames - 1) + 0.5f);
						if (f < 0) f = 0;
						if (f >= gVideoTotalFrames) f = gVideoTotalFrames - 1;
						if (gTimelineDragSide == 1)
						{
							gVideoExportIn = f;
							if (gVideoExportIn > gVideoExportOut) gVideoExportIn = gVideoExportOut;
							gVideoCurrentFrame = gVideoExportIn;
						}
						else
						{
							gVideoExportOut = f;
							if (gVideoExportOut < gVideoExportIn) gVideoExportOut = gVideoExportIn;
							gVideoCurrentFrame = gVideoExportOut;
						}
						// Preview follows the dragged marker (loaded after Render())
						gVideoPendingFrame = gVideoCurrentFrame;
						ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
						if (gTimelineDragSide == 1)
						{
							int inS = (int)((double)gVideoExportIn / gVideoFps);
							ImGui::SetTooltip("In: f%d %02d:%02d", gVideoExportIn, inS / 60, inS % 60);
						}
						else
						{
							int outS = (int)((double)gVideoExportOut / gVideoFps);
							ImGui::SetTooltip("Out: f%d %02d:%02d", gVideoExportOut, outS / 60, outS % 60);
						}
					}
					else
						gTimelineDragSide = 0;
				}
			}
			else
				gTimelineDragSide = 0;

			// Keyframe controls
			if (gKeyframesLoaded)
			{
				ImGui::Separator();
				bool onKey = false;
				for (int i = 0; i < gKeyframeCount; i++)
				{
					if (gKeyframes[i].frame == gVideoCurrentFrame)
					{
						onKey = true;
						break;
					}
				}

				if (onKey)
				{
					if (ImGui::Button("Update key"))
					{
						gKeyframeSuspendCapture = true;
						keyframe_upsert(gVideoCurrentFrame);
						gKeyframeSuspendCapture = false;
					}
					ImGui::SameLine();
					if (ImGui::Button("Delete key"))
					{
						keyframe_delete(gVideoCurrentFrame);
					}
					ImGui::SameLine();
					// Copy key: snapshot from the keyframe at current frame
					if (ImGui::Button("Copy key"))
					{
						for (int i = 0; i < gKeyframeCount; i++)
						{
							if (gKeyframes[i].frame == gVideoCurrentFrame && gKeyframes[i].snapshot)
							{
								if (gKeyframeClipboard) json_value_free(gKeyframeClipboard);
								gKeyframeClipboard = json_value_deep_copy(gKeyframes[i].snapshot);
								break;
							}
						}
					}
				}
				else
				{
					if (ImGui::Button("Add key"))
					{
						gKeyframeSuspendCapture = true;
						keyframe_upsert(gVideoCurrentFrame);
						gKeyframeSuspendCapture = false;
					}
				}

				// Paste key: always visible when clipboard has data
				if (gKeyframeClipboard)
				{
					ImGui::SameLine();
					if (ImGui::Button("Paste key"))
					{
						// Replace or insert at current frame (keeps sorted order)
						keyframe_set_snapshot(gVideoCurrentFrame,
							json_value_deep_copy(gKeyframeClipboard));
						gKeyframeSuspendCapture = true;
						keyframe_apply(gVideoCurrentFrame);
						gKeyframeSuspendCapture = false;
					}
				}

				// Navigate between keys
				if (gKeyframeCount > 0)
				{
					ImGui::SameLine();
					if (ImGui::Button("|< key"))
					{
						// Jump to first key
						int bestFrame = gKeyframes[0].frame;
						for (int i = 1; i < gKeyframeCount; i++)
							if (gKeyframes[i].frame < bestFrame)
								bestFrame = gKeyframes[i].frame;
						gVideoPendingFrame = bestFrame;
					}
					ImGui::SameLine();
					if (ImGui::Button("< key"))
					{
						// Jump to prev key
						int bestFrame = -1;
						for (int i = 0; i < gKeyframeCount; i++)
						{
							if (gKeyframes[i].frame < gVideoCurrentFrame)
							{
								if (bestFrame < 0 || gKeyframes[i].frame > bestFrame)
									bestFrame = gKeyframes[i].frame;
							}
						}
						if (bestFrame >= 0) gVideoPendingFrame = bestFrame;
					}
					ImGui::SameLine();
					if (ImGui::Button("> key"))
					{
						// Jump to next key
						int bestFrame = -1;
						for (int i = 0; i < gKeyframeCount; i++)
						{
							if (gKeyframes[i].frame > gVideoCurrentFrame)
							{
								if (bestFrame < 0 || gKeyframes[i].frame < bestFrame)
									bestFrame = gKeyframes[i].frame;
							}
						}
						if (bestFrame >= 0) gVideoPendingFrame = bestFrame;
					}
					ImGui::SameLine();
					if (ImGui::Button(">| key"))
					{
						// Jump to last key
						int bestFrame = gKeyframes[0].frame;
						for (int i = 1; i < gKeyframeCount; i++)
							if (gKeyframes[i].frame > bestFrame)
								bestFrame = gKeyframes[i].frame;
						gVideoPendingFrame = bestFrame;
					}
				}

				ImGui::SameLine();
				ImGui::Text(" %d key%s", gKeyframeCount, gKeyframeCount == 1 ? "" : "s");
				ImGui::SameLine();
				if (ImGui::Checkbox("Interpolate", &gOptInterpolateKeys))
				{
					gLastAppliedKeyframeIdx = -1;
					gLastInterpFrame = -1;
				}
			}

		}

		ImGui::End();

		int gDirtyPreUI = gDirty;
		if (ImGui::Begin("Modifiers"))
		{
			// Presets bar (M5): named snapshots in <startup>/presets/*.json
			static std::vector<std::string> s_presetList;
			static int s_presetSel = -1;
			static char s_presetName[64] = "";
			static bool s_presetRefresh = true;
			static bool s_renameMode = false;
			static std::string s_presetDir;
			if (s_presetRefresh)
			{
				s_presetRefresh = false;
				preset_list_names(s_presetList);
				preset_dir_path(s_presetDir);
				if (s_presetSel >= (int)s_presetList.size())
					s_presetSel = (int)s_presetList.size() - 1;
			}
			ImGui::TextUnformatted("Presets");
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", s_presetDir.c_str());
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
			const char *curPre = (s_presetSel >= 0 && s_presetSel < (int)s_presetList.size())
				? s_presetList[s_presetSel].c_str() : "(no presets)";
			if (ImGui::BeginCombo("##preset_list", curPre))
			{
				for (int pi = 0; pi < (int)s_presetList.size(); pi++)
				{
					bool sel = (pi == s_presetSel);
					if (ImGui::Selectable(s_presetList[pi].c_str(), sel)) s_presetSel = pi;
					if (sel) ImGui::SetItemDefaultFocus();
				}
				if (s_presetList.empty())
					ImGui::TextDisabled("No presets yet");
				ImGui::EndCombo();
			}
			ImGui::SameLine();
			if (ImGui::Button("Load") && s_presetSel >= 0 && s_presetSel < (int)s_presetList.size())
			{
				std::string p = platform::path_join(s_presetDir, s_presetList[s_presetSel] + ".json");
				loadpreset_file(p.c_str());
			}
			ImGui::SameLine();
			{
				static int s_presetDelSel = -1;
				static Uint32 s_presetDelTick = 0;
				bool delArmed = (s_presetSel >= 0 && s_presetDelSel == s_presetSel &&
					SDL_GetTicks() - s_presetDelTick < 3000);
				if (ImGui::Button(delArmed ? "Confirm?" : "Del") && s_presetSel >= 0 && s_presetSel < (int)s_presetList.size())
				{
					if (delArmed)
					{
						std::string p = platform::path_join(s_presetDir, s_presetList[s_presetSel] + ".json");
						if (platform::remove_file(p))
							ui_status_set(1, "Preset deleted: %s", s_presetList[s_presetSel].c_str());
						else
							ui_status_set(2, "Failed to delete preset");
						s_presetDelSel = -1;
						s_presetRefresh = true;
					}
					else
					{
						s_presetDelSel = s_presetSel;
						s_presetDelTick = SDL_GetTicks();
					}
				}
			}
			ImGui::SameLine();
			if (ImGui::Button("Ren") && s_presetSel >= 0 && s_presetSel < (int)s_presetList.size())
			{
				strncpy(s_presetName, s_presetList[s_presetSel].c_str(), sizeof(s_presetName) - 1);
				s_presetName[sizeof(s_presetName) - 1] = 0;
				s_renameMode = true;
			}
			ImGui::SameLine();
			if (ImGui::Button("Refresh")) { s_presetRefresh = true; s_renameMode = false; }

			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
			ImGui::InputTextWithHint("##preset_name", "preset name", s_presetName, sizeof(s_presetName));
			ImGui::SameLine();
			{
				static char s_overwriteConfirm[64] = "";
				static Uint32 s_overwriteTick = 0;
				bool owArmed = s_presetName[0] && strcmp(s_overwriteConfirm, s_presetName) == 0 &&
					SDL_GetTicks() - s_overwriteTick < 3000;
				const char *saveLabel = s_renameMode ? "Rename" : (owArmed ? "Overwrite?" : "Save as");
				if (ImGui::Button(saveLabel) && s_presetName[0])
				{
					char safe[64];
					preset_sanitize_name(s_presetName, safe, sizeof(safe));
					std::string p = platform::path_join(s_presetDir, std::string(safe) + ".json");
					if (s_renameMode && s_presetSel >= 0 && s_presetSel < (int)s_presetList.size())
					{
						std::string oldPath = platform::path_join(s_presetDir, s_presetList[s_presetSel] + ".json");
						if (safe[0] && oldPath != p && !platform::file_exists(p))
						{
							std::error_code ec;
							std::filesystem::rename(std::filesystem::u8path(oldPath), std::filesystem::u8path(p), ec);
							if (!ec)
							{
								s_presetRefresh = true;
								s_renameMode = false;
								s_presetName[0] = 0;
							}
							else
								ui_status_set(2, "Failed to rename preset");
						}
						else if (!safe[0])
							s_renameMode = false;
						else if (oldPath != p)
							ui_status_set(2, "Preset name already exists");
						else
							s_renameMode = false;
					}
					else
					{
						bool exists = safe[0] && platform::file_exists(p);
						if (exists && !owArmed)
						{
							strncpy(s_overwriteConfirm, s_presetName, sizeof(s_overwriteConfirm) - 1);
							s_overwriteConfirm[sizeof(s_overwriteConfirm) - 1] = 0;
							s_overwriteTick = SDL_GetTicks();
						}
						else
						{
							if (preset_save_named(s_presetName))
							{
								s_presetRefresh = true;
								s_presetName[0] = 0;
							}
							s_overwriteConfirm[0] = 0;
						}
					}
				}
			}
			ImGui::Separator();

			ImGui::BeginChild("Mod");
			modifier_ui();
			ImGui::EndChild();
		}
		ImGui::End();

		// Auto-capture: if modifier UI changed gDirty from 0->1 in video mode
		if (gVideoMode && gKeyframesLoaded && !gKeyframeSuspendCapture
			&& gDirty == 1 && gDirtyPreUI == 0)
		{
			keyframe_upsert(gVideoCurrentFrame);
		}

		if (gOptTrackFile && !gVideoMode && gSourceImageName)
		{
			int fd = getFileDate(gSourceImageName);
			if (fd != gSourceImageDate)
				loadimg(gSourceImageName);
		}

		if (gDirtyPic && !gVideoMode)
		{
			// Loaded images are reloaded from disk (fresh source pixels);
			// the startup fractal is regenerated and re-registered as source.
			if (gSourceImageName && gSourceImageData)
				loadimg(gSourceImageName);
			else
				generateimg();
		}

		if (gVideoExportActive)
			poll_video_export();
		if (gExportQueueRunning && !gVideoExportActive && !gExportRunning)
		{
			if (!gExportQueue.empty())
			{
				ExportQueueJob job = gExportQueue.front();
				gExportQueue.erase(gExportQueue.begin());
				export_apply_job(job);
				export_clamp_range();
				start_video_export();
			}
			else
				gExportQueueRunning = false;
		}

		// Undo/Redo history: record debounced edits from UI/menu changes.
		if (s_histSkipNextNote)
		{
			s_histSkipNextNote = false;
			history_set_baseline();
		}
		else if (gDirty && !(gVideoMode && gKeyframesLoaded))
		{
			history_note_change();
		}
		else if (gDirty)
		{
			// Keyframe mode: edits belong to the current keyframe, not history.
			s_histSkipNextNote = true;
		}
		if (s_histPending && SDL_GetTicks() - s_histLastEditTick >= kHistDebounceMs)
			history_commit_pending();

		if (gDirty)
		{
			Uint64 t0 = SDL_GetPerformanceCounter();
			process_image();
			gDevice->filter();
			gImageEpoch++;
			Uint64 t1 = SDL_GetPerformanceCounter();
			Uint64 freq = SDL_GetPerformanceFrequency();
			if (freq > 0)
				gLastProcessMs = (float)((double)(t1 - t0) * 1000.0 / (double)freq);

			update_texture(gTextureProc, gBitmapProc);
			update_texture(gTextureSpec, gBitmapSpec);
			
			gDirty = 0;
			gDirtyPic = 0;

#ifdef _WIN32
			if (gOptTopmost)
				SetWindowPos(wminfo.info.win.window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
			else
				SetWindowPos(wminfo.info.win.window, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
#endif
				
		}

		// Debounced keyframe sidecar write: flush ~500ms after the last change (2.3)
		if (gKeyframesSidecarDirty && SDL_GetTicks() - gKeyframesSidecarLastChange >= 500)
			keyframe_flush_sidecar();

		// Periodic workspace autosave (M5)
		{
			Uint32 now = SDL_GetTicks();
			if (s_autosaveDirty && s_autosaveLastTick == 0)
				s_autosaveLastTick = now;
			if (gOptAutosave && s_autosaveDirty && !gVideoExportActive
				&& now - s_autosaveLastTick >= kAutosaveIntervalMs)
			{
				char ap[MAX_PATH];
				autosave_path(ap, sizeof(ap));
				if (saveworkspace_to(ap))
				{
					s_autosaveDirty = false;
					s_autosaveLastTick = 0;
				}
				else
					s_autosaveLastTick = now;
			}
		}

        // Unsaved changes prompt before quitting.
        if (s_quitRequested)
        {
            s_quitRequested = false;
            ImGui::OpenPopup("Unsaved changes##quit");
        }
        if (ImGui::BeginPopupModal("Unsaved changes##quit", NULL, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted("The workspace has unsaved changes.");
            if (ImGui::Button("Save"))
            {
                saveworkspace();
                if (!s_workspaceDirty) { done = true; ImGui::CloseCurrentPopup(); }
            }
            ImGui::SameLine();
            if (ImGui::Button("Discard"))
            {
                done = true;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        // Rendering
        glViewport(0, 0, (int)ImGui::GetIO().DisplaySize.x, (int)ImGui::GetIO().DisplaySize.y);
        glClearColor(clear_color.x, clear_color.y, clear_color.z, clear_color.w);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui::Render();
        if (uiSmoke)
        {
            if (GImGui->DebugDrawIdConflictsId != 0 || GImGui->HoveredIdPreviousFrameItemCount > 1)
            {
                uiSmokeIdConflicts++;
                if (uiSmokeIdConflicts <= 3)
                    fprintf(stderr, "ui-smoke: ID conflict at frame %d (count=%d)\n",
                        uiSmokeFrame, GImGui->HoveredIdPreviousFrameItemCount);
            }
        }
        ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData());

        // Queue pending scrub request (outside ImGui render pass). The actual
        // ffmpeg decode runs on the FrameLoader worker thread; completed
        // frames are applied by poll_video_frame() without blocking the UI.
        if (gVideoPendingFrame >= 0)
        {
            request_video_frame(gVideoPendingFrame);
            gVideoPendingFrame = -1;
        }
        bool dirtyBeforePoll = (gDirty != 0);
        poll_video_frame();
        if (!dirtyBeforePoll && gDirty)
            s_histSkipNextNote = true;  // frame/keyframe apply, not a user edit

        // Video playback: auto-advance frames at the video's FPS. Only issue
        // the next request when the previous frame has arrived, so a slow
        // decode slows playback instead of flooding/skipping frames.
        if (gVideoMode && gVideoPlaying && !gVideoExportActive && !gExportRunning
            && !gVideoRequestInFlight)
        {
            Uint32 now = SDL_GetTicks();
            Uint32 frameMs = (gVideoFps > 0.0) ? (Uint32)(1000.0 / gVideoFps) : 40;
            if (now - gVideoPlayLastTick >= frameMs)
            {
                gVideoPlayLastTick = now;
                int next = gVideoCurrentFrame + 1;
                int playEnd = (gVideoTotalFrames > 1) ? gVideoTotalFrames - 1 : 0;
                if (gVideoExportOut >= 0 && gVideoExportOut < gVideoTotalFrames)
                    playEnd = gVideoExportOut;
                if (next <= playEnd)
                    request_video_frame(next);
                else if (gOptVideoLoop)
                {
                    int loopStart = (gVideoExportIn >= 0 && gVideoExportIn <= playEnd) ? gVideoExportIn : 0;
                    request_video_frame(loopStart);
                }
                else
                    gVideoPlaying = false;
            }
        }

        SDL_GL_SwapWindow(window);
        if (uiSmoke)
        {
            uiSmokeFrame++;
            if (uiSmokeFrame >= uiSmokeFrames)
                done = true;
        }
    }

    // Don't lose keyframe edits made within the debounce window (2.3)
    keyframe_flush_sidecar();
    gFrameLoader.stop();

    if (uiSmoke)
    {
        if (uiSmokeIdConflicts > 0)
            fprintf(stderr, "FAIL ui_smoke: %d ID conflict frame(s)\n", uiSmokeIdConflicts);
        else
            fprintf(stderr, "PASS ui_smoke: %d frames, no ID conflicts\n", uiSmokeFrame);
    }

    // Cleanup
    if (!pipe_mode)
    {
        ImGui_ImplOpenGL2_Shutdown();
        ImGui_ImplSDL2_Shutdown();
        ImGui::DestroyContext();
        SDL_GL_DeleteContext(glcontext);  
        SDL_DestroyWindow(window);
        SDL_Quit();
    }

    if (uiSmoke && uiSmokeIdConflicts > 0)
        return 2;
    return 0;
}
