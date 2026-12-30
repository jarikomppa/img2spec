// videopipeline.h — video decode / navigation.
// Textually included into main.cpp after globals and keyframe forward
// declarations; uses gDevice, bitmaps, textures, gDirty flags.
// GUI preview uses an asynchronous video::FrameLoader (persistent ffmpeg
// stream + request coalescing), so scrubbing and playback never block the UI
// thread on a per-frame process spawn. A synchronous helper remains for
// callers that need an immediate frame.
#pragma once

#include "video/frame_loader.h"
#include "video/video_decode.h"

static video::FrameLoader gFrameLoader;
static uint64_t gVideoRequestToken = 0;
static bool gVideoRequestInFlight = false;

// Copy a decoded RGB24 frame into the source/device buffers, apply the
// effective keyframe and refresh the Original texture.
static void video_apply_frame(int frameNum, const unsigned char *buf)
{
	int vw = gVideoWidth;
	int vh = gVideoHeight;
	if (!buf || vw <= 0 || vh <= 0) return;

	// Store original frame as RGBA in gSourceImageData (for ScalePosModifier)
	if (gSourceImageData)
		stbi_image_free(gSourceImageData);
	gSourceImageData = (unsigned int *)malloc((size_t)vw * (size_t)vh * 4);
	gSourceImageX = vw;
	gSourceImageY = vh;

	if (gSourceImageData)
		core::rgb24_to_word(vw * vh, buf, gSourceImageData);

	// Copy into device buffer (clipped to device resolution)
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

	// Apply effective keyframe if it changed
	if (gKeyframesLoaded && gKeyframeCount > 0)
		keyframe_apply(frameNum);

	// Update Original texture so the window shows the current scrubbed frame
	update_texture(gTextureOrig, gBitmapOrig);
}

// Synchronous single-frame decode (blocking). GUI paths prefer
// request_video_frame()/poll_video_frame(); this stays for load fallback and
// headless callers.
void get_video_frame(int frameNum)
{
	gDirty = 1;
	gDirtyPic = 1;
	// Clamp to the valid range (defensive: seeking past EOF yields no output)
	if (frameNum < 0) frameNum = 0;
	if (gVideoTotalFrames > 0 && frameNum >= gVideoTotalFrames)
		frameNum = gVideoTotalFrames - 1;
	gVideoCurrentFrame = frameNum;

	if (gVideoWidth <= 0 || gVideoHeight <= 0) return;

	double sec = (double)frameNum / gVideoFps;
	int vw = gVideoWidth;
	int vh = gVideoHeight;

	std::vector<unsigned char> buf((size_t)vw * (size_t)vh * 3);
	std::string err;
	if (!video::decode_frame(gVideoFilename, sec, vw, vh, buf.data(), &err))
	{
		fprintf(stderr, "DIAG: get_video_frame(%d) %s\n", frameNum, err.c_str());
		return;
	}
	video_apply_frame(frameNum, buf.data());
}

// Queue an asynchronous frame request (coalesces scrub requests). If the
// loader is unavailable, falls back to a synchronous decode.
static void request_video_frame(int frameNum)
{
	if (frameNum < 0) frameNum = 0;
	if (gVideoTotalFrames > 0 && frameNum >= gVideoTotalFrames)
		frameNum = gVideoTotalFrames - 1;

	if (!gFrameLoader.running())
	{
		get_video_frame(frameNum);
		gVideoRequestToken = 0;
		gVideoRequestInFlight = false;
		return;
	}
	gVideoRequestToken = gFrameLoader.request(frameNum);
	gVideoRequestInFlight = (gVideoRequestToken != 0);
}

// Non-blocking poll from the main loop; applies the latest completed frame.
static void poll_video_frame()
{
	if (!gVideoMode || !gFrameLoader.running())
		return;
	video::FrameResult res;
	if (!gFrameLoader.take(&res))
		return;
	if (res.token != gVideoRequestToken)
		return;  // stale result from a superseded request

	gVideoRequestInFlight = false;
	if (!res.ok)
	{
		fprintf(stderr, "DIAG: video frame %d decode failed: %s\n", res.frame, res.error.c_str());
		return;
	}
	gVideoCurrentFrame = res.frame;
	video_apply_frame(res.frame, res.rgb.data());
	gDirty = 1;
	gDirtyPic = 1;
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
	gVideoPendingFrame = -1;
	gFrameLoader.stop();
	gVideoRequestToken = 0;
	gVideoRequestInFlight = false;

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

	// Load keyframe sidecar before the first frame so a key at frame 0 is
	// applied to the initially displayed frame.
	keyframe_load_sidecar();

	// Decode the first frame synchronously so the window has content as soon
	// as the load returns; subsequent frames use the async loader.
	if (gFrameLoader.start(filename, vw, vh, gVideoFps))
	{
		uint64_t token = gFrameLoader.request(0);
		gVideoRequestToken = token;
		gVideoRequestInFlight = (token != 0);
		video::FrameResult res;
		if (token && gFrameLoader.wait_for(token, &res, 15000) && res.token == token)
		{
			gVideoRequestInFlight = false;
			if (res.ok)
			{
				gVideoCurrentFrame = res.frame;
				video_apply_frame(res.frame, res.rgb.data());
				gDirty = 1;
				gDirtyPic = 1;
			}
			else
			{
				fprintf(stderr, "DIAG: load_video initial frame failed: %s\n", res.error.c_str());
			}
		}
		else
		{
			gVideoRequestToken = 0;
			gVideoRequestInFlight = false;
			fprintf(stderr, "DIAG: load_video initial frame timed out\n");
		}
	}
	else
	{
		get_video_frame(0);
	}

	// Arm auto-capture: allow modifier changes to create keyframes
	// even if no sidecar existed yet
	if (!gKeyframesLoaded)
		gKeyframesLoaded = true;
}
