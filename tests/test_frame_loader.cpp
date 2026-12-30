// Unit test for video::FrameLoader.
// Generates a short synthetic clip with ffmpeg, checks that the async loader
// returns the same pixels as the synchronous video::decode_frame(), serves
// sequential frames from a persistent decoder, coalesces rapid requests and
// handles backwards seeks. Returns 77 (CTest SKIP_RETURN_CODE) if ffmpeg is
// not available.
#include "video/frame_loader.h"
#include "video/video_decode.h"
#include "platform/process.h"
#include "platform/platform.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static const int W = 64;
static const int H = 48;
static const double FPS = 10.0;

static bool decode_reference(const std::string& file, int frame,
	std::vector<unsigned char>* out, std::string* err)
{
	out->resize((size_t)W * H * 3);
	return video::decode_frame(file, (double)frame / FPS, W, H, out->data(), err);
}

static bool expect_frame(video::FrameLoader* loader, const std::string& file,
	int frame, int timeout_ms, const char* label)
{
	uint64_t token = loader->request(frame);
	if (token == 0)
	{
		fprintf(stderr, "FAIL %s: request(%d) returned 0\n", label, frame);
		return false;
	}
	video::FrameResult result;
	if (!loader->wait_for(token, &result, timeout_ms))
	{
		fprintf(stderr, "FAIL %s: wait_for(frame %d) timed out\n", label, frame);
		return false;
	}
	if (!result.ok)
	{
		fprintf(stderr, "FAIL %s: frame %d decode error: %s\n", label, frame, result.error.c_str());
		return false;
	}
	if (result.token != token || result.frame != frame)
	{
		fprintf(stderr, "FAIL %s: token/frame mismatch got token=%llu frame=%d\n",
			label, (unsigned long long)result.token, result.frame);
		return false;
	}
	std::vector<unsigned char> ref;
	std::string err;
	if (!decode_reference(file, frame, &ref, &err))
	{
		fprintf(stderr, "FAIL %s: reference decode frame %d failed: %s\n", label, frame, err.c_str());
		return false;
	}
	if (result.rgb.size() != ref.size() || memcmp(result.rgb.data(), ref.data(), ref.size()) != 0)
	{
		fprintf(stderr, "FAIL %s: frame %d pixels differ from synchronous decode_frame\n", label, frame);
		return false;
	}
	return true;
}

int main(int argc, char** argv)
{
	std::string path = (argc > 1) ? argv[1] : "frame_loader_test_input.avi";

	// Check ffmpeg availability first.
	platform::ProcessResult probe = platform::run_capture({"ffmpeg", "-version"});
	if (!probe.started)
	{
		fprintf(stderr, "SKIP frame_loader: ffmpeg not found\n");
		return 77;
	}

	std::vector<std::string> gen;
	gen.push_back("ffmpeg");
	gen.push_back("-y");
	gen.push_back("-v");
	gen.push_back("error");
	gen.push_back("-f");
	gen.push_back("lavfi");
	gen.push_back("-i");
	gen.push_back("testsrc=size=64x48:rate=10:duration=1");
	gen.push_back("-c:v");
	gen.push_back("mpeg4");
	gen.push_back("-q:v");
	gen.push_back("2");
	gen.push_back("-pix_fmt");
	gen.push_back("yuv420p");
	gen.push_back(path);
	platform::ProcessResult made = platform::run_capture(gen);
	if (!made.started || made.exit_code != 0)
	{
		fprintf(stderr, "SKIP frame_loader: could not generate test clip (exit %d)\n", made.exit_code);
		std::remove(path.c_str());
		return 77;
	}

	bool ok = true;
	video::FrameLoader loader;
	if (!loader.start(path, W, H, FPS))
	{
		fprintf(stderr, "FAIL frame_loader: start() failed\n");
		std::remove(path.c_str());
		return 1;
	}

	// Sequential frames 0..3 must match the legacy per-frame decode path.
	for (int f = 0; ok && f < 4; f++)
		ok = expect_frame(&loader, path, f, 15000, "sequential");

	// Rapid request coalescing: both queued immediately, the last one wins.
	if (ok)
	{
		loader.request(5);
		uint64_t token = loader.request(7);
		video::FrameResult result;
		if (token == 0 || !loader.wait_for(token, &result, 15000) || !result.ok || result.token != token || result.frame != 7)
		{
			fprintf(stderr, "FAIL coalesce: expected frame 7 result\n");
			ok = false;
		}
		else
		{
			std::vector<unsigned char> ref;
			std::string err;
			if (!decode_reference(path, 7, &ref, &err) ||
				result.rgb != ref)
			{
				fprintf(stderr, "FAIL coalesce: frame 7 pixels differ\n");
				ok = false;
			}
		}
	}

	// A token superseded by a newer request must not block wait_for().
	if (ok)
	{
		uint64_t oldToken = loader.request(6);
		uint64_t newToken = loader.request(8);
		video::FrameResult result;
		if (oldToken == 0 || newToken == 0 || oldToken == newToken)
		{
			fprintf(stderr, "FAIL superseded: bad tokens\n");
			ok = false;
		}
		else if (loader.wait_for(oldToken, &result, 15000))
		{
			fprintf(stderr, "FAIL superseded: wait_for(oldToken) should fail\n");
			ok = false;
		}
		else if (!loader.wait_for(newToken, &result, 15000) || !result.ok ||
			result.token != newToken || result.frame != 8)
		{
			fprintf(stderr, "FAIL superseded: newer token result missing\n");
			ok = false;
		}
	}

	// Backwards seek and cached-frame repeat.
	if (ok) ok = expect_frame(&loader, path, 2, 15000, "backward");
	if (ok) ok = expect_frame(&loader, path, 2, 15000, "cached-repeat");
	if (ok) ok = expect_frame(&loader, path, 0, 15000, "restart-at-zero");

	// Non-blocking take(): poll until the result is ready.
	if (ok)
	{
		uint64_t token = loader.request(4);
		video::FrameResult result;
		bool got = false;
		for (int i = 0; i < 300 && !got; i++)
		{
			if (loader.take(&result))
			{
				got = true;
				break;
			}
			platform::sleep_ms(20);
		}
		if (!got || result.token != token || !result.ok || result.frame != 4)
		{
			fprintf(stderr, "FAIL take: no frame 4 result\n");
			ok = false;
		}
	}

	loader.stop();
	loader.stop();  // idempotent

	// Restart after stop.
	if (ok)
	{
		if (!loader.start(path, W, H, FPS))
		{
			fprintf(stderr, "FAIL restart: start() failed\n");
			ok = false;
		}
		else
		{
			ok = expect_frame(&loader, path, 1, 15000, "restarted");
		}
	}

	loader.stop();
	std::remove(path.c_str());

	if (!ok)
		return 1;
	printf("PASS frame_loader: sequential, seek, coalesce, take, restart\n");
	return 0;
}
