// video_decode.h — ffprobe metadata query and single-frame ffmpeg decoding.
// Uses the platform process layer (no shell, no popen/cmd.exe).
#pragma once

#include <stddef.h>
#include <string>

namespace video
{
	struct VideoInfo
	{
		int width;
		int height;
		int fps_num;
		int fps_den;
		double duration;
		bool fps_ok;

		VideoInfo()
			: width(0), height(0), fps_num(25000), fps_den(1000),
			  duration(0.0), fps_ok(false)
		{
		}
	};

	// Parse ffprobe frame-rate strings: "num/den" or plain number.
	bool parse_fps_str(const char* s, int* num, int* den);

	// Parse combined ffprobe CSV output:
	//   line 1: width,height,avg_frame_rate,r_frame_rate
	//   line 2: duration
	bool parse_ffprobe_combined(const char* out, VideoInfo* info);

	// Query width/height/fps/duration via one combined ffprobe call, falling
	// back to the legacy separate calls. On failure returns false and, when
	// non-empty, fills error with a user-facing message.
	bool probe(const std::string& filename, VideoInfo* info, std::string* error);

	// Decode one frame at `seconds` at width x height RGB24 into rgb_out.
	bool decode_frame(const std::string& filename, double seconds,
		int width, int height, unsigned char* rgb_out, std::string* error);
}
