#include "video_decode.h"

#include "platform/process.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace video
{
	bool parse_fps_str(const char* s, int* num, int* den)
	{
		if (!s || !s[0] || !num || !den)
			return false;
		if (strchr(s, '/'))
		{
			int n = 0, d = 1;
			if (sscanf(s, "%d/%d", &n, &d) != 2 || d <= 0 || n <= 0)
				return false;
			*num = n;
			*den = d;
			return true;
		}
		double f = atof(s);
		if (f <= 0)
			return false;
		*num = (int)(f * 1000 + 0.5);
		*den = 1000;
		return true;
	}

	bool parse_ffprobe_combined(const char* out, VideoInfo* info)
	{
		if (!out || !info)
			return false;

		char line1[256];
		const char* nl = strchr(out, '\n');
		size_t n = nl ? (size_t)(nl - out) : strlen(out);
		if (n == 0 || n >= sizeof(line1))
			return false;
		memcpy(line1, out, n);
		line1[n] = 0;

		char fpsAvg[64] = "", fpsR[64] = "";
		int tw = 0, th = 0;
		// NOTE: %[^,] (not %s) so "0/0,30/1" splits into two fields.
		if (sscanf(line1, "%d,%d,%63[^,],%63s", &tw, &th, fpsAvg, fpsR) < 3)
			return false;
		if (tw <= 0 || th <= 0)
			return false;

		int tnum = 0, tden = 1;
		bool fpsOk = parse_fps_str(fpsAvg, &tnum, &tden) || parse_fps_str(fpsR, &tnum, &tden);

		if (!nl)
			return false;
		double tdur = atof(nl + 1);
		if (tdur <= 0)
			return false;

		info->width = tw;
		info->height = th;
		info->duration = tdur;
		if (fpsOk)
		{
			info->fps_num = tnum;
			info->fps_den = tden;
			info->fps_ok = true;
		}
		else
		{
			info->fps_num = 25000;
			info->fps_den = 1000;
			info->fps_ok = false;
		}
		return true;
	}

	static platform::ProcessResult run_ffprobe(const std::vector<std::string>& args)
	{
		return platform::run_capture(args);
	}

	bool probe(const std::string& filename, VideoInfo* info, std::string* error)
	{
		if (error)
			error->clear();
		if (!info)
			return false;
		VideoInfo result;
		result.width = 0;
		result.height = 0;

		// Single combined call: resolution + fps + duration.
		// avg_frame_rate first (playback speed), r_frame_rate as fallback.
		std::vector<std::string> args;
		args.push_back("ffprobe");
		args.push_back("-v");
		args.push_back("error");
		args.push_back("-select_streams");
		args.push_back("v:0");
		args.push_back("-show_entries");
		args.push_back("stream=width,height,avg_frame_rate,r_frame_rate");
		args.push_back("-show_entries");
		args.push_back("format=duration");
		args.push_back("-of");
		args.push_back("csv=p=0");
		args.push_back(filename);

		platform::ProcessResult res = run_ffprobe(args);
		if (res.started && parse_ffprobe_combined(res.output.c_str(), &result))
		{
			*info = result;
			return true;
		}

		// Fallback: separate calls (legacy behavior).
		std::vector<std::string> base;
		base.push_back("ffprobe");
		base.push_back("-v");
		base.push_back("error");
		base.push_back("-select_streams");
		base.push_back("v:0");

		// Resolution
		std::vector<std::string> resArgs = base;
		resArgs.push_back("-show_entries");
		resArgs.push_back("stream=width,height");
		resArgs.push_back("-of");
		resArgs.push_back("csv=p=0");
		resArgs.push_back(filename);
		res = run_ffprobe(resArgs);
		if (!res.started)
		{
			if (error)
				*error = "ffprobe error: can't get video info\n";
			return false;
		}
		if (sscanf(res.output.c_str(), "%d,%d", &result.width, &result.height) != 2)
			return false;

		// Duration
		std::vector<std::string> durArgs;
		durArgs.push_back("ffprobe");
		durArgs.push_back("-v");
		durArgs.push_back("error");
		durArgs.push_back("-show_entries");
		durArgs.push_back("format=duration");
		durArgs.push_back("-of");
		durArgs.push_back("csv=p=0");
		durArgs.push_back(filename);
		res = run_ffprobe(durArgs);
		if (!res.started)
			return false;
		result.duration = atof(res.output.c_str());

		// Frame rate: avg first, r fallback, then 25 fps default.
		std::vector<std::string> fpsArgs = base;
		fpsArgs.push_back("-show_entries");
		fpsArgs.push_back("stream=avg_frame_rate");
		fpsArgs.push_back("-of");
		fpsArgs.push_back("csv=p=0");
		fpsArgs.push_back(filename);
		res = run_ffprobe(fpsArgs);
		bool fpsOk = res.started && parse_fps_str(res.output.c_str(), &result.fps_num, &result.fps_den);
		if (!fpsOk)
		{
			std::vector<std::string> rArgs = base;
			rArgs.push_back("-show_entries");
			rArgs.push_back("stream=r_frame_rate");
			rArgs.push_back("-of");
			rArgs.push_back("csv=p=0");
			rArgs.push_back(filename);
			res = run_ffprobe(rArgs);
			fpsOk = res.started && parse_fps_str(res.output.c_str(), &result.fps_num, &result.fps_den);
		}
		if (!fpsOk)
		{
			result.fps_num = 25000;
			result.fps_den = 1000;
		}
		result.fps_ok = fpsOk;
		*info = result;
		return true;
	}

	bool decode_frame(const std::string& filename, double seconds,
		int width, int height, unsigned char* rgb_out, std::string* error)
	{
		if (error)
			error->clear();
		if (width <= 0 || height <= 0 || !rgb_out)
			return false;

		char ss[64];
		char size[64];
		snprintf(ss, sizeof(ss), "%.3f", seconds);
		snprintf(size, sizeof(size), "%dx%d", width, height);

		std::vector<std::string> args;
		args.push_back("ffmpeg");
		args.push_back("-nostdin");
		args.push_back("-ss");
		args.push_back(ss);
		args.push_back("-i");
		args.push_back(filename);
		args.push_back("-vframes");
		args.push_back("1");
		args.push_back("-f");
		args.push_back("rawvideo");
		args.push_back("-pix_fmt");
		args.push_back("rgb24");
		args.push_back("-s");
		args.push_back(size);
		args.push_back("-v");
		args.push_back("quiet");
		args.push_back("-");

		platform::PipeStream* stream = NULL;
		platform::Process* proc = NULL;
		if (!platform::spawn_stdout_pipe(args, false, &stream, &proc))
		{
			if (error)
				*error = "pipe open failed";
			return false;
		}

		const size_t expected = (size_t)width * (size_t)height * 3;
		size_t total = 0;
		while (total < expected)
		{
			size_t n = platform::read_pipe(stream, rgb_out + total, expected - total);
			if (n == 0)
				break;
			total += n;
		}
		platform::close_pipe_stream(stream);
		int exitCode = platform::wait_process(proc);
		platform::free_process(proc);
		(void)exitCode;

		if (total != expected)
		{
			if (error)
			{
				char buf[128];
				snprintf(buf, sizeof(buf), "short read %lu/%lu",
					(unsigned long)total, (unsigned long)expected);
				*error = buf;
			}
			return false;
		}
		return true;
	}
}
