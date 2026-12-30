#include "frame_loader.h"

#include "platform/process.h"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

namespace video
{
	struct FrameLoader::Impl
	{
		struct DecoderStream
		{
			platform::PipeStream* pipe;
			platform::Process* proc;
			int next_frame;

			DecoderStream() : pipe(NULL), proc(NULL), next_frame(0) {}
		};

		std::string filename;
		int width;
		int height;
		double fps;

		std::thread worker;
		std::mutex mutex;
		std::mutex stream_mutex;  // guards active_proc vs stop()/close_stream()
		std::condition_variable work_cv;
		std::condition_variable done_cv;

		platform::Process* active_proc;  // decoded process owned by the worker
		bool started;
		bool stop_requested;
		bool has_pending;
		uint64_t next_token;
		uint64_t pending_token;
		int pending_frame;
		bool has_done;
		FrameResult done;

		Impl()
			: active_proc(NULL), width(0), height(0), fps(25.0), started(false),
			  stop_requested(false), has_pending(false), next_token(1),
			  pending_token(0), pending_frame(0), has_done(false)
		{
		}

		~Impl()
		{
			stop();
		}

		void close_stream(DecoderStream* stream)
		{
			if (!stream)
				return;
			if (stream->pipe)
			{
				platform::close_pipe_stream(stream->pipe);
				stream->pipe = NULL;
			}
			if (stream->proc)
			{
				std::lock_guard<std::mutex> lock(stream_mutex);
				platform::Process* proc = stream->proc;
				platform::terminate_process(proc);
				platform::wait_process(proc);
				if (active_proc == proc)
					active_proc = NULL;
				platform::free_process(proc);
				stream->proc = NULL;
			}
			stream->next_frame = 0;
		}

		bool read_frame(platform::PipeStream* pipe, std::vector<unsigned char>* out)
		{
			const size_t expected = (size_t)width * (size_t)height * 3u;
			out->resize(expected);
			size_t total = 0;
			while (total < expected)
			{
				size_t n = platform::read_pipe(pipe, out->data() + total, expected - total);
				if (n == 0)
					break;
				total += n;
			}
			return total == expected;
		}

		bool spawn_at(int frame, DecoderStream* stream, std::string* error)
		{
			std::lock_guard<std::mutex> stream_lock(stream_mutex);
			{
				std::lock_guard<std::mutex> lock(mutex);
				if (stop_requested)
				{
					if (error)
						*error = "stopped";
					return false;
				}
			}
			char ss[64];
			char size[64];
			double seconds = (fps > 0.0) ? (double)frame / fps : 0.0;
			std::snprintf(ss, sizeof(ss), "%.3f", seconds);
			std::snprintf(size, sizeof(size), "%dx%d", width, height);

			std::vector<std::string> args;
			args.push_back("ffmpeg");
			args.push_back("-nostdin");
			args.push_back("-ss");
			args.push_back(ss);
			args.push_back("-i");
			args.push_back(filename);
			args.push_back("-f");
			args.push_back("rawvideo");
			args.push_back("-pix_fmt");
			args.push_back("rgb24");
			args.push_back("-s");
			args.push_back(size);
			args.push_back("-v");
			args.push_back("quiet");
			args.push_back("-");

			if (!platform::spawn_stdout_pipe(args, true, &stream->pipe, &stream->proc))
			{
				if (error)
					*error = "ffmpeg pipe open failed";
				return false;
			}
			active_proc = stream->proc;
			stream->next_frame = frame;
			return true;
		}

		bool decode_one(DecoderStream* stream, int frame,
			std::vector<unsigned char>* out, std::string* error)
		{
			bool tried_sequential = false;
			if (stream->pipe && stream->next_frame == frame)
			{
				tried_sequential = true;
				if (read_frame(stream->pipe, out))
				{
					stream->next_frame = frame + 1;
					return true;
				}
				// Sequential read failed (EOF or truncated): restart at frame.
				close_stream(stream);
			}
			else if (stream->pipe)
			{
				// Requested frame is not the next one in the current decoder
				// stream (seek / skip): restart ffmpeg at the requested time.
				close_stream(stream);
			}

			if (!stream->pipe)
			{
				if (!spawn_at(frame, stream, error))
					return false;
			}
			if (!read_frame(stream->pipe, out))
			{
				if (error)
				{
					if (tried_sequential)
						*error = "decode failed after end of stream";
					else
						*error = "short frame read";
				}
				close_stream(stream);
				return false;
			}
			stream->next_frame = frame + 1;
			return true;
		}

		void worker_main()
		{
			DecoderStream stream;
			int cached_frame = -1;
			std::vector<unsigned char> cached_rgb;

			for (;;)
			{
				uint64_t token = 0;
				int frame = 0;
				{
					std::unique_lock<std::mutex> lock(mutex);
					work_cv.wait(lock, [this] { return stop_requested || has_pending; });
					if (stop_requested)
						break;
					token = pending_token;
					frame = pending_frame;
					has_pending = false;
				}

				FrameResult result;
				result.token = token;
				result.frame = frame;

				const size_t expected = (size_t)width * (size_t)height * 3u;
				if (frame == cached_frame && cached_rgb.size() == expected)
				{
					result.ok = true;
					result.rgb = cached_rgb;
				}
				else
				{
					result.ok = decode_one(&stream, frame, &result.rgb, &result.error);
					if (result.ok)
					{
						cached_frame = frame;
						cached_rgb = result.rgb;
					}
				}

				bool stop = false;
				bool stale = false;
				{
					std::lock_guard<std::mutex> lock(mutex);
					stop = stop_requested;
					stale = has_pending;
					if (!stop && !stale)
					{
						done = std::move(result);
						has_done = true;
						done_cv.notify_all();
					}
				}
				if (stop)
					break;
				if (stale)
					continue;  // newer request coalesced; decode it next
			}

			close_stream(&stream);
		}

		void stop()
		{
			if (worker.joinable())
			{
				{
					std::lock_guard<std::mutex> lock(mutex);
					stop_requested = true;
					has_pending = false;
					done_cv.notify_all();
				}
				work_cv.notify_all();
				// Wake the worker if it is blocked reading from ffmpeg.
				{
					std::lock_guard<std::mutex> lock(stream_mutex);
					if (active_proc)
						platform::terminate_process(active_proc);
				}
				worker.join();
			}
			{
				std::lock_guard<std::mutex> lock(mutex);
				started = false;
				stop_requested = false;
				has_pending = false;
				has_done = false;
				done = FrameResult();
				pending_token = 0;
				next_token = 1;
			}
		}
	};

	FrameLoader::FrameLoader() : impl_(new Impl()) {}

	FrameLoader::~FrameLoader()
	{
		impl_->stop();
		delete impl_;
		impl_ = NULL;
	}

	bool FrameLoader::start(const std::string& filename, int width, int height, double fps)
	{
		impl_->stop();
		if (filename.empty() || width <= 0 || height <= 0 || fps <= 0.0)
			return false;
		{
			std::lock_guard<std::mutex> lock(impl_->mutex);
			impl_->filename = filename;
			impl_->width = width;
			impl_->height = height;
			impl_->fps = fps;
			impl_->started = true;
			impl_->stop_requested = false;
			impl_->has_pending = false;
			impl_->has_done = false;
			impl_->pending_token = 0;
			impl_->next_token = 1;
		}
		impl_->worker = std::thread(&Impl::worker_main, impl_);
		return true;
	}

	void FrameLoader::stop()
	{
		impl_->stop();
	}

	bool FrameLoader::running() const
	{
		std::lock_guard<std::mutex> lock(impl_->mutex);
		return impl_->started;
	}

	uint64_t FrameLoader::request(int frame)
	{
		std::lock_guard<std::mutex> lock(impl_->mutex);
		if (!impl_->started)
			return 0;
		uint64_t token = impl_->next_token++;
		impl_->pending_frame = frame;
		impl_->pending_token = token;
		impl_->has_pending = true;
		// Older completed result is obsolete as soon as a newer request arrives.
		impl_->has_done = false;
		impl_->done = FrameResult();
		impl_->work_cv.notify_one();
		return token;
	}

	bool FrameLoader::take(FrameResult* out)
	{
		if (!out)
			return false;
		std::lock_guard<std::mutex> lock(impl_->mutex);
		if (!impl_->has_done)
			return false;
		*out = std::move(impl_->done);
		impl_->done = FrameResult();
		impl_->has_done = false;
		return true;
	}

	bool FrameLoader::wait_for(uint64_t token, FrameResult* out, int timeout_ms)
	{
		if (!out)
			return false;
		std::unique_lock<std::mutex> lock(impl_->mutex);
		// Wake on any completed result: a result for a newer token means this
		// token was superseded by request() and can never complete.
		auto match = [this] {
			return impl_->stop_requested || impl_->has_done;
		};
		if (timeout_ms < 0)
			impl_->done_cv.wait(lock, match);
		else if (!impl_->done_cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), match))
			return false;
		if (impl_->stop_requested || !impl_->has_done || impl_->done.token != token)
			return false;  // leave a newer result in place for take()
		*out = std::move(impl_->done);
		impl_->done = FrameResult();
		impl_->has_done = false;
		return true;
	}
}
