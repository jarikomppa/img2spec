// frame_loader.h — asynchronous video frame loader for the GUI preview.
//
// A single worker thread owns one ffmpeg stdout pipe. Sequential requests are
// served from the already-running decoder (no new process per frame), while a
// seek closes the old pipe and starts ffmpeg at the requested timestamp.
// Requests are coalesced: the GUI may issue many scrub requests; only the
// latest pending one is decoded and stale results are dropped.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace video
{
	struct FrameResult
	{
		uint64_t token;
		int frame;
		bool ok;
		std::string error;
		std::vector<unsigned char> rgb;  // RGB24, width * height * 3 bytes

		FrameResult() : token(0), frame(-1), ok(false) {}
	};

	class FrameLoader
	{
	public:
		FrameLoader();
		~FrameLoader();

		FrameLoader(const FrameLoader&) = delete;
		FrameLoader& operator=(const FrameLoader&) = delete;

		// Configures the loader and starts the worker thread. Any previous
		// session is stopped first. Width/height are the decoded frame size.
		bool start(const std::string& filename, int width, int height, double fps);
		void stop();
		bool running() const;

		// Queues a request, replacing any older pending one. Returns a token
		// that identifies the result; 0 means the loader is not running.
		uint64_t request(int frame);

		// Non-blocking: returns true and moves out the latest completed result.
		bool take(FrameResult* out);

		// Blocks until the result for `token` completes (or timeout_ms < 0
		// waits forever). Returns false on timeout/stopped loader. On success
		// *out may still be ok == false if decoding failed.
		bool wait_for(uint64_t token, FrameResult* out, int timeout_ms = -1);

	private:
		struct Impl;
		Impl* impl_;
	};
}
