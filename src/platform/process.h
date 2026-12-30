// process.h — cross-platform child process helpers without a shell.
// All functions take argv vectors and launch executables directly, so paths
// with spaces work on every platform and no .bat/.cmd/cmd.exe is required.
#pragma once

#include <stddef.h>
#include <string>
#include <vector>

namespace platform
{
	struct Process;
	struct PipeStream;
	struct Pipeline;

	struct ProcessResult
	{
		bool started;
		int exit_code;
		std::string output;
		ProcessResult() : started(false), exit_code(-1) {}
	};

	// Runs argv, waits for completion and captures stdout.
	ProcessResult run_capture(const std::vector<std::string>& argv);

	// Spawns argv with stdin connected to the null device and stdout connected
	// to an anonymous pipe. stderr is inherited unless to_null_stderr is true.
	bool spawn_stdout_pipe(const std::vector<std::string>& argv,
		bool to_null_stderr,
		PipeStream** out_stream,
		Process** out_process);

	// Reads up to bytes from the pipe; returns 0 on EOF/error.
	size_t read_pipe(PipeStream* stream, void* buffer, size_t bytes);
	// Closes the read end. The process keeps running until wait_process().
	void close_pipe_stream(PipeStream* stream);

	// Waits for the process and returns its exit code (or -1 on failure).
	int wait_process(Process* process);
	// Asks the process to stop; does not wait.
	void terminate_process(Process* process);
	// Frees the process handle. Call after wait_process().
	void free_process(Process* process);

	// Spawns a chain of stages: stdout of stage i is connected to stdin of
	// stage i+1. Stderr of every stage is appended to log_path (or discarded
	// if log_path is NULL/empty).
	bool start_pipeline(const std::vector<std::vector<std::string>>& stages,
		const char* log_path,
		Pipeline** out_pipeline);
	// Non-blocking check. Returns false once all processes have exited.
	bool pipeline_running(Pipeline* pipeline);
	// Exit code after pipeline_running() returned false: the last stage's
	// code, or the first nonzero code among the stages.
	int pipeline_exit_code(Pipeline* pipeline);
	// Terminates any still-running stages and blocks until they exit.
	void pipeline_terminate(Pipeline* pipeline);
	// Frees the pipeline (terminating any running processes first).
	void pipeline_free(Pipeline* pipeline);
}
