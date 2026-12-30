// videopipeline.h — video decode / navigation (Phase 3 lite).
// Textually included into main.cpp after globals and keyframe forward
// declarations; uses gDevice, bitmaps, textures, gDirty flags.
// Heavy lifting (ffprobe/ffmpeg command lines and process spawning) lives in
// video/video_decode.* and platform/process.*.
#pragma once

#include "video/video_decode.h"

void get_video_frame(int frameNum)
{
	gDirty = 1;
	gDirtyPic = 1;
	// Clamp to the valid range (defensive: seeking past EOF yields no output)
	if (frameNum < 0) frameNum = 0;
	if (gVideoTotalFrames > 0 && frameNum >= gVideoTotalFrames)
		frameNum = gVideoTotalFrames - 1;
	gVideoCurrentFrame = frameNum;

	if (gVideoWidth == 0 || gVideoHeight == 0) return;

	double sec = (double)frameNum / gVideoFps;
	int vw = gVideoWidth;
	int vh = gVideoHeight;

	unsigned char *buf = new unsigned char[vw * vh * 3];
	std::string err;
	if (!video::decode_frame(gVideoFilename, sec, vw, vh, buf, &err))
	{
		fprintf(stderr, "DIAG: get_video_frame(%d) %s\n", frameNum, err.c_str());
		delete[] buf;
		return;
	}

	// Store original frame as RGBA in gSourceImageData (for ScalePosModifier)
	if (gSourceImageData)
		stbi_image_free(gSourceImageData);
	gSourceImageData = (unsigned int *)malloc(vw * vh * 4);
	gSourceImageX = vw;
	gSourceImageY = vh;

	if (gSourceImageData)
	{
		for (int i = 0; i < vw * vh; i++)
		{
			int r = buf[i * 3 + 0];
			int g = buf[i * 3 + 1];
			int b = buf[i * 3 + 2];
			gSourceImageData[i] = r | (g << 8) | (b << 16) | 0xff000000;
		}
	}

	// Copy into device buffer (centered, clipped — triggers modifiers + filter)
	for (int y = 0; y < gDevice->mYRes; y++)
	{
		for (int x = 0; x < gDevice->mXRes; x++)
		{
			int pix = 0xff000000;
			if (x < vw && y < vh)
			{
				int r = buf[(y * vw + x) * 3 + 0];
				int g = buf[(y * vw + x) * 3 + 1];
				int b = buf[(y * vw + x) * 3 + 2];
				pix = r | (g << 8) | (b << 16) | 0xff000000;
			}
			gBitmapOrig[y * gDevice->mXRes + x] = pix;
		}
	}

	delete[] buf;

	// Apply effective keyframe if it changed
	if (gKeyframesLoaded && gKeyframeCount > 0)
		keyframe_apply(frameNum);

	// Update Original texture so the window shows the current scrubbed frame
	update_texture(gTextureOrig, gBitmapOrig);
}

void load_video(const char *filename)
{
	if (!filename) return;

	// Flush any pending sidecar write for the previous video before switching
	keyframe_flush_sidecar();
	// Clear any existing keyframes from previous video
	keyframe_clear();
	gVideoPlaying = false;
	gVideoPlayLastTick = 0;

	video::VideoInfo info;
	std::string err;
	if (!video::probe(filename, &info, &err))
	{
		if (!err.empty())
			printf("%s", err.c_str());
		return;
	}

	int vw = info.width;
	int vh = info.height;
	int num = info.fps_num;
	int den = info.fps_den;
	double dur = info.duration;

	gVideoWidth = vw;
	gVideoHeight = vh;
	gVideoDuration = dur;
	gVideoFpsNum = num;
	gVideoFpsDen = den;
	gVideoFps = (den > 0) ? (double)num / den : 25.0;
	if (gVideoFps <= 0) { gVideoFps = 25.0; gVideoFpsNum = 25000; gVideoFpsDen = 1000; }

	gVideoTotalFrames = (int)(gVideoDuration * gVideoFps + 0.5);
	gVideoCurrentFrame = 0;
	gVideoExportIn = 0;
	gVideoExportOut = (gVideoTotalFrames > 1) ? (gVideoTotalFrames - 1) : 0;
	gTimelineDragSide = 0;
	gVideoMode = true;
	strcpy(gVideoFilename, filename);

	// Загружаем первый кадр
	get_video_frame(0);

	// Load keyframe sidecar for this video
	keyframe_load_sidecar();

	// Arm auto-capture: allow modifier changes to create keyframes
	// even if no sidecar existed yet
	if (!gKeyframesLoaded)
		gKeyframesLoaded = true;
}
