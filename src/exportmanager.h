// exportmanager.h — video export: ffmpeg orchestration (Phase 3).
// Textually included into main.cpp; uses export options (gOptExport*),
// video/keyframe state, the device, modifier stack and pipe-mode helpers.
// The three-stage pipeline (decode ffmpeg -> img2spec --pipe -> encode ffmpeg)
// is spawned directly through platform/process.* without a shell or .bat file.
#pragma once

#include "platform/platform.h"
#include "platform/process.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// Persistent export status shown in the Export window after the job ends:
// 0 = none, 1 = success, 2 = error, 3 = info (running/cancelled).
static int gVideoExportStatusKind = 0;
static char gVideoExportStatus[512] = "";

static void export_set_status(int kind, const char *fmt, ...)
{
	gVideoExportStatusKind = kind;
	va_list args;
	va_start(args, fmt);
	std::vsnprintf(gVideoExportStatus, sizeof(gVideoExportStatus), fmt, args);
	va_end(args);
	gVideoExportStatus[sizeof(gVideoExportStatus) - 1] = 0;
}

static int gExportRunning = 0;
static platform::Pipeline* gExportPipeline = NULL;
static double gExportRangeSecs = 0.0;  // progress denominator (range duration)
static int gExportRangeFrames = 0;     // decode progress denominator (range frames)
static long gDecodeLogPos = 0;         // incremental read pos in decode -progress file
static long gExportLogPos = 0;         // incremental read pos in encode -progress file
static Uint32 gExportStartTicks = 0;   // SDL_GetTicks() at export start (for ETA)

#ifdef _WIN32
#include <windows.h>
static int gInExportFunc = 0;
static int gLastExportCheckpoint = 0;

static LONG WINAPI exportVectoredHandler(EXCEPTION_POINTERS *ep)
{
	if (gInExportFunc)
	{
		DWORD code = ep->ExceptionRecord->ExceptionCode;
		std::string logPath = platform::path_join(gUserConfigDir[0] ? gUserConfigDir : gStartupCwd, "img2spec_crash.log");
		FILE *cf = fopen(logPath.c_str(), "a");
		if (cf)
		{
			SYSTEMTIME st;
			GetLocalTime(&st);
			fprintf(cf, "[%04d-%02d-%02d %02d:%02d:%02d] CRASH in start_video_export() at checkpoint %d: exception code=0x%08lX addr=0x%p\n",
				st.wYear, st.wMonth, st.wDay,
				st.wHour, st.wMinute, st.wSecond,
				gLastExportCheckpoint, code,
				(void*)ep->ExceptionRecord->ExceptionAddress);
			fclose(cf);
		}
		fprintf(stderr, "CRASH at checkpoint %d: code=0x%08lX addr=0x%p\n",
			gLastExportCheckpoint, code, (void*)ep->ExceptionRecord->ExceptionAddress);
		gExportRunning = 0;
		gVideoExportActive = false;
		return EXCEPTION_EXECUTE_HANDLER;
	}
	return EXCEPTION_CONTINUE_SEARCH;
}
#endif

static std::string export_temp_path(const char* name)
{
	std::string tempDir = platform::path_join(gStartupCwd, "temp");
	return platform::path_join(tempDir, name);
}

// Remove the service files plus per-frame dumps (temp/scr, temp/png).
static void export_cleanup_temp_files()
{
	static const char* serviceFiles[] = {
		"img2spec_export_progress.txt",
		"img2spec_export_decode_progress.txt",
		"img2spec_export.bat",
		"img2spec_export.isw",
		"img2spec_export_keys.json",
		"img2spec_export_stderr.log"
	};
	for (size_t i = 0; i < sizeof(serviceFiles) / sizeof(serviceFiles[0]); ++i)
		platform::remove_file(export_temp_path(serviceFiles[i]));
	std::string tempDir = platform::path_join(gStartupCwd, "temp");
	platform::remove_dir_files(platform::path_join(tempDir, "scr"));
	platform::remove_dir_files(platform::path_join(tempDir, "png"));
}

// Split a user-supplied ffmpeg extra-params string into argv tokens.
// Supports double/single quotes and basic backslash escaping.
static std::vector<std::string> export_split_args(const char* text)
{
	std::vector<std::string> out;
	if (!text)
		return out;
	const char* p = text;
	while (*p)
	{
		while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
			++p;
		if (!*p)
			break;
		std::string tok;
		char quote = 0;
		bool hasContent = false;
		while (*p)
		{
			char c = *p;
			if (quote)
			{
				if (c == quote)
				{
					quote = 0;
					++p;
				}
				else if (c == '\\' && (p[1] == quote || p[1] == '\\'))
				{
					tok.push_back(p[1]);
					p += 2;
				}
				else
				{
					tok.push_back(c);
					++p;
				}
				hasContent = true;
			}
			else
			{
				if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
					break;
				if (c == '"' || c == '\'')
				{
					quote = c;
					++p;
					hasContent = true;
				}
				else if (c == '\\' && (p[1] == '"' || p[1] == '\\'))
				{
					tok.push_back(p[1]);
					p += 2;
					hasContent = true;
				}
				else
				{
					tok.push_back(c);
					++p;
					hasContent = true;
				}
			}
		}
		if (hasContent)
			out.push_back(tok);
	}
	return out;
}

void start_video_export()
{
	gVideoExportStatusKind = 0;
	gVideoExportStatus[0] = 0;
#ifdef _WIN32
	gInExportFunc = 1;
	gLastExportCheckpoint = 0;
#endif

	if (gOptExportFilename[0] == 0)
	{
		export_set_default_filename();
	}
	export_clamp_range();

	int rangeIn = gVideoExportIn;
	int rangeOut = gVideoExportOut;
	if (gVideoTotalFrames > 1)
	{
		if (rangeIn < 0) rangeIn = 0;
		if (rangeOut >= gVideoTotalFrames) rangeOut = gVideoTotalFrames - 1;
		if (rangeIn > rangeOut) rangeIn = rangeOut;
	}
	else
	{
		rangeIn = 0; rangeOut = 0;
	}
	int rangeFrames = rangeOut - rangeIn + 1;
	if (rangeFrames < 1) rangeFrames = 1;
	double rangeSecs = (gVideoFps > 0.0) ? (double)rangeFrames / gVideoFps : 0.0;
	gExportRangeSecs = rangeSecs;
	gExportRangeFrames = rangeFrames;
	gExportStartTicks = SDL_GetTicks();
	gDecodeLogPos = 0;
	gExportLogPos = 0;
	double inSec = (gVideoFps > 0.0) ? (double)rangeIn / gVideoFps : 0.0;
	bool isGif = (gOptExportFormat == 2);

	// Ensure temp/ (and optional per-frame dump dirs) exist.
	std::string tempDir = platform::path_join(gStartupCwd, "temp");
	platform::ensure_dir(tempDir);

	std::string dumpScrDir;
	std::string dumpPngDir;
	if (gOptExportDumpScr)
	{
		dumpScrDir = platform::path_join(tempDir, "scr");
		platform::ensure_dir(dumpScrDir);
	}
	if (gOptExportDumpPng)
	{
		dumpPngDir = platform::path_join(tempDir, "png");
		platform::ensure_dir(dumpPngDir);
	}

	std::string exePath = platform::self_executable_path();
	if (exePath.empty())
	{
		gExportRunning = 0;
		gVideoExportActive = false;
		fprintf(stderr, "Export: cannot determine executable path\n");
		export_set_status(2, "Export failed: cannot determine executable path");
#ifdef _WIN32
		gInExportFunc = 0;
#endif
		return;
	}

	// Save current workspace (modifiers + device) to temp file.
	std::string workspacePath = platform::path_join(tempDir, "img2spec_export.isw");

	build_applystack();
	JSON_Value *root_value = json_value_init_object();
	JSON_Object *root = json_value_get_object(root_value);
	json_object_dotset_string(root, "About.WhatIsThis", "Image Spectrumizer " VERSION " workspace file");
	json_object_dotset_string(root, "About.Magic", "0x50534D49");
	json_object_dotset_number(root, "About.Version", 4);

#define WRITECONFIG(x) json_object_dotset_number(root, "Config." #x, x);
	WRITECONFIG(gDeviceId);
#undef WRITECONFIG

	serialize_snapshot_to_json(root);
	json_serialize_to_file_pretty(root_value, workspacePath.c_str());
	json_value_free(root_value);

	std::string exportAbsPath = platform::path_join(gStartupCwd, gOptExportFilename);

	// Framerate string: -r 60 or -r 24000/1001
	char fpsStr[32];
	if (gVideoFpsDen == 1)
		_snprintf(fpsStr, sizeof(fpsStr), "%d", gVideoFpsNum);
	else
		_snprintf(fpsStr, sizeof(fpsStr), "%d/%d", gVideoFpsNum, gVideoFpsDen);

	static const char *loglevel_names[] = {"info", "error", "warning", "verbose", "debug"};
	int loglevel_idx = gOptExportLoglevel;
	if (loglevel_idx < 0 || loglevel_idx > 4) loglevel_idx = 0;
	const char *loglevelStr = loglevel_names[loglevel_idx];

	std::string progressPath = platform::path_join(tempDir, "img2spec_export_progress.txt");
	FILE *pf = fopen(progressPath.c_str(), "w");
	if (pf) fclose(pf);

	// Decode-side progress: frame= lines, works at any loglevel. This is the
	// only progress source that moves during GIF export (palettegen buffers
	// all frames, so the encoder reports nothing until the very end).
	std::string decodeProgressPath = platform::path_join(tempDir, "img2spec_export_decode_progress.txt");
	pf = fopen(decodeProgressPath.c_str(), "w");
	if (pf) fclose(pf);

	// Save keyframes to temp file for pipe mode if any exist.
	std::string keysPath;
	if (gKeyframeCount > 0)
	{
		keysPath = platform::path_join(tempDir, "img2spec_export_keys.json");
		JSON_Value *kv = json_value_init_object();
		JSON_Object *ko = json_value_get_object(kv);
		json_object_dotset_number(ko, "Video.FpsNum", gVideoFpsNum);
		json_object_dotset_number(ko, "Video.FpsDen", gVideoFpsDen);
		json_object_dotset_number(ko, "Video.TotalFrames", gVideoTotalFrames);
		json_object_set_value(ko, "Keys", json_value_init_array());
		JSON_Array *karr = json_object_get_array(ko, "Keys");
		for (int i = 0; i < gKeyframeCount; i++)
		{
			JSON_Value *entryVal = json_value_init_object();
			json_array_append_value(karr, entryVal);
			JSON_Object *entry = json_value_get_object(entryVal);
			// Pipe frames are numbered from 0 within the exported range, so
			// shift keyframes by the range start. Keys before the range become
			// negative and still act as the effective starting state.
			json_object_dotset_number(entry, "frame", gKeyframes[i].frame - rangeIn);
			if (gKeyframes[i].snapshot)
			{
				JSON_Object *snap = json_value_get_object(gKeyframes[i].snapshot);
				size_t fieldCount = json_object_get_count(snap);
				for (size_t j = 0; j < fieldCount; j++)
				{
					const char *key = json_object_get_name(snap, j);
					JSON_Value *val = json_object_get_value(snap, key);
					json_object_set_value(entry, key, json_value_deep_copy(val));
				}
			}
		}
		json_serialize_to_file_pretty(kv, keysPath.c_str());
		json_value_free(kv);
	}

	char ssBuf[64], sizeBuf[64], inSecBuf[64], rangeSecsBuf[64];
	_snprintf(ssBuf, sizeof(ssBuf), "%.3f", inSec);
	_snprintf(sizeBuf, sizeof(sizeBuf), "%dx%d", gDevice->mXRes, gDevice->mYRes);
	_snprintf(inSecBuf, sizeof(inSecBuf), "%.3f", inSec);
	_snprintf(rangeSecsBuf, sizeof(rangeSecsBuf), "%.3f", rangeSecs);

	// Stage 1: decode source video to raw RGB24 on stdout.
	std::vector<std::string> decodeArgs;
	decodeArgs.push_back("ffmpeg");
	decodeArgs.push_back("-loglevel");
	decodeArgs.push_back(loglevelStr);
	decodeArgs.push_back("-ss");
	decodeArgs.push_back(ssBuf);
	decodeArgs.push_back("-i");
	decodeArgs.push_back(gVideoFilename);
	decodeArgs.push_back("-frames:v");
	decodeArgs.push_back(std::to_string(rangeFrames));
	decodeArgs.push_back("-progress");
	decodeArgs.push_back(decodeProgressPath);
	decodeArgs.push_back("-f");
	decodeArgs.push_back("rawvideo");
	decodeArgs.push_back("-pix_fmt");
	decodeArgs.push_back("rgb24");
	decodeArgs.push_back("-");

	// Stage 2: this executable in --pipe mode.
	std::vector<std::string> pipeArgs;
	pipeArgs.push_back(exePath);
	pipeArgs.push_back(workspacePath);
	pipeArgs.push_back("--pipe");
	pipeArgs.push_back("--width");
	pipeArgs.push_back(std::to_string(gVideoWidth));
	pipeArgs.push_back("--height");
	pipeArgs.push_back(std::to_string(gVideoHeight));
	if (!keysPath.empty())
	{
		pipeArgs.push_back("--keys");
		pipeArgs.push_back(keysPath);
	}
	if (gOptInterpolateKeys)
		pipeArgs.push_back("--interpolate");
	if (gOptExportDumpScr)
	{
		pipeArgs.push_back("--dump-scr");
		pipeArgs.push_back(dumpScrDir);
	}
	if (gOptExportDumpPng)
	{
		pipeArgs.push_back("--dump-png");
		pipeArgs.push_back(dumpPngDir);
	}

	// Stage 3: encode raw RGBA from pipe (plus optional source audio).
	std::vector<std::string> encodeArgs;
	encodeArgs.push_back("ffmpeg");
	encodeArgs.push_back("-loglevel");
	encodeArgs.push_back(loglevelStr);
	encodeArgs.push_back("-y");
	encodeArgs.push_back("-sws_flags");
	encodeArgs.push_back("neighbor");
	encodeArgs.push_back("-f");
	encodeArgs.push_back("rawvideo");
	encodeArgs.push_back("-pix_fmt");
	encodeArgs.push_back("rgba");
	encodeArgs.push_back("-s");
	encodeArgs.push_back(sizeBuf);
	encodeArgs.push_back("-framerate");
	encodeArgs.push_back(fpsStr);
	encodeArgs.push_back("-i");
	encodeArgs.push_back("-");

	if (isGif)
	{
		encodeArgs.push_back("-progress");
		encodeArgs.push_back(progressPath);
		char gifFilter[256];
		_snprintf(gifFilter, sizeof(gifFilter),
			"scale=iw*%d:-1:flags=neighbor,split[s0][s1];[s0]palettegen=max_colors=256[p];[s1][p]paletteuse=dither=bayer",
			gOptExportScale);
		encodeArgs.push_back("-vf");
		encodeArgs.push_back(gifFilter);
	}
	else
	{
		encodeArgs.push_back("-ss");
		encodeArgs.push_back(inSecBuf);
		encodeArgs.push_back("-t");
		encodeArgs.push_back(rangeSecsBuf);
		encodeArgs.push_back("-i");
		encodeArgs.push_back(gVideoFilename);
		encodeArgs.push_back("-progress");
		encodeArgs.push_back(progressPath);
		char scaleFilter[128];
		_snprintf(scaleFilter, sizeof(scaleFilter), "scale=iw*%d:-1:flags=neighbor", gOptExportScale);
		encodeArgs.push_back("-vf");
		encodeArgs.push_back(scaleFilter);
		encodeArgs.push_back("-map");
		encodeArgs.push_back("0:v:0");
		encodeArgs.push_back("-map");
		encodeArgs.push_back("1:a:0?");
		encodeArgs.push_back("-c:a");
		encodeArgs.push_back("aac");
		encodeArgs.push_back("-shortest");
	}

	// User extra params.
	std::vector<std::string> extra = export_split_args(gOptExportExtraParams);
	encodeArgs.insert(encodeArgs.end(), extra.begin(), extra.end());

	// Encoder-specific args (mp4/mkv only; GIF uses palette filter above).
	if (isGif)
	{
		encodeArgs.push_back(exportAbsPath);
	}
	else
	{
		switch (gOptExportEncoder)
		{
		case 0: // NVIDIA NVENC
		{
			encodeArgs.push_back("-c:v");
			encodeArgs.push_back("hevc_nvenc");
			encodeArgs.push_back("-profile:v");
			encodeArgs.push_back("main");
			encodeArgs.push_back("-pix_fmt");
			encodeArgs.push_back("yuv420p");
			encodeArgs.push_back("-preset");
			encodeArgs.push_back("fast");
			if (gOptExportFormat == 0)
			{
				encodeArgs.push_back("-movflags");
				encodeArgs.push_back("+faststart");
			}
			encodeArgs.push_back("-rc");
			encodeArgs.push_back("constqp");
			encodeArgs.push_back("-qp");
			encodeArgs.push_back(std::to_string(gOptExportQuality));
			encodeArgs.push_back(exportAbsPath);
			break;
		}
		case 1: // AMD AMF
		{
			std::string q = std::to_string(gOptExportQuality);
			encodeArgs.push_back("-c:v");
			encodeArgs.push_back("hevc_amf");
			encodeArgs.push_back("-rc");
			encodeArgs.push_back("cqp");
			encodeArgs.push_back("-qp_p");
			encodeArgs.push_back(q);
			encodeArgs.push_back("-qp_i");
			encodeArgs.push_back(q);
			encodeArgs.push_back("-pix_fmt");
			encodeArgs.push_back("yuv420p");
			encodeArgs.push_back(exportAbsPath);
			break;
		}
		default: // CPU x264
		{
			encodeArgs.push_back("-c:v");
			encodeArgs.push_back("libx264");
			encodeArgs.push_back("-crf");
			encodeArgs.push_back(std::to_string(gOptExportQuality));
			encodeArgs.push_back("-pix_fmt");
			encodeArgs.push_back("yuv420p");
			encodeArgs.push_back(exportAbsPath);
			break;
		}
		}
	}

	std::string logPath = platform::path_join(tempDir, "img2spec_export_stderr.log");

	std::vector<std::vector<std::string>> stages;
	stages.push_back(decodeArgs);
	stages.push_back(pipeArgs);
	stages.push_back(encodeArgs);

	platform::Pipeline* pipeline = NULL;
	if (!platform::start_pipeline(stages, logPath.c_str(), &pipeline))
	{
		gExportRunning = 0;
		gVideoExportProgress = 0.0f;
		gVideoExportActive = false;
		fprintf(stderr, "Export: failed to start pipeline\n");
		export_set_status(2, "Export failed: could not start ffmpeg pipeline");
#ifdef _WIN32
		gInExportFunc = 0;
#endif
		return;
	}

	gExportPipeline = pipeline;
	gExportRunning = 1;
	gVideoExportProgress = 0.0f;
	gVideoExportActive = true;
	export_set_status(3, "Exporting...");
	gDecodeLogPos = 0;
	gExportLogPos = 0;

#ifdef _WIN32
	gInExportFunc = 0;
#endif
}

void poll_video_export()
{
	if (!gExportRunning || !gExportPipeline)
		return;

	if (platform::pipeline_running(gExportPipeline))
	{
		float pDec = -1.0f;
		{
			std::string decPath = export_temp_path("img2spec_export_decode_progress.txt");
			FILE *df = fopen(decPath.c_str(), "r");
			if (df)
			{
				fseek(df, gDecodeLogPos, SEEK_SET);
				char line[512];
				int lastFrame = -1;
				while (fgets(line, sizeof(line), df))
				{
					char *t = strstr(line, "frame=");
					if (t)
					{
						int fr = -1;
						if (sscanf(t, "frame=%d", &fr) == 1 && fr > lastFrame)
							lastFrame = fr;
					}
				}
				long newPos = ftell(df);
				if (newPos >= 0) gDecodeLogPos = newPos;
				fclose(df);
				if (lastFrame >= 0 && gExportRangeFrames > 0)
				{
					pDec = (float)lastFrame / (float)gExportRangeFrames;
					if (pDec > 1.0f) pDec = 1.0f;
				}
			}
		}

		std::string progPath = export_temp_path("img2spec_export_progress.txt");
		FILE *pf = fopen(progPath.c_str(), "r");
		if (pf)
		{
			fseek(pf, gExportLogPos, SEEK_SET);
			char line[512];
			while (fgets(line, sizeof(line), pf))
			{
				char *t = strstr(line, "out_time=");
				if (t)
				{
					double denom = (gExportRangeSecs > 0.0) ? gExportRangeSecs : gVideoDuration;
					int h, m;
					double s;
					if (sscanf(t, "out_time=%d:%d:%lf", &h, &m, &s) >= 3)
					{
						double secs = h * 3600.0 + m * 60.0 + s;
						if (denom > 0.0)
						{
							float p = (float)(secs / denom);
							if (p > 1.0f) p = 1.0f;
							if (pDec >= 0.0f && pDec > p) p = pDec;
							gVideoExportProgress = p;
						}
					}
					else if (sscanf(t, "out_time=%lf", &s) >= 1)
					{
						if (denom > 0.0)
						{
							float p = (float)(s / denom);
							if (p > 1.0f) p = 1.0f;
							if (pDec >= 0.0f && pDec > p) p = pDec;
							gVideoExportProgress = p;
						}
					}
				}
			}
			long newPos = ftell(pf);
			if (newPos >= 0) gExportLogPos = newPos;
			fclose(pf);
		}
		if (pDec >= 0.0f && pDec > gVideoExportProgress)
			gVideoExportProgress = pDec;
	}
	else
	{
		int exitCode = platform::pipeline_exit_code(gExportPipeline);
		platform::pipeline_free(gExportPipeline);
		gExportPipeline = NULL;

		fprintf(stderr, "DIAG: poll_video_export() export process exited with code %d\n", exitCode);
		gExportRunning = 0;

		if (exitCode != 0)
			fprintf(stderr, "Export: encoding failed (exit code %d)\n", exitCode);

		if (gOptExportCleanup)
			export_cleanup_temp_files();

		if (exitCode == 0)
		{
			gVideoExportProgress = 1.0f;
			fprintf(stderr, "Export complete: %s\n", gOptExportFilename);
			export_set_status(1, "Export complete: %s", gOptExportFilename);
		}
		else
		{
			gVideoExportProgress = 0.0f;
			fprintf(stderr, "Export failed: %s\n", gOptExportFilename);
			export_set_status(2, "Export failed (exit code %d): %s", exitCode, gOptExportFilename);
		}
		gVideoExportActive = false;
	}
}

void cancel_video_export()
{
	if (gExportPipeline)
	{
		platform::pipeline_free(gExportPipeline);
		gExportPipeline = NULL;
	}
	gExportRunning = 0;
	gVideoExportActive = false;
	export_set_status(3, "Export cancelled");
}
