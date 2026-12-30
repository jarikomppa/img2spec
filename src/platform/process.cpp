#include "process.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>

#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace platform
{
	// ------------------------------------------------------------------
	// Shared helpers
	// ------------------------------------------------------------------
	static int normalize_exit_code(int raw)
	{
		// Windows returns unsigned 32-bit codes; keep them observable as int.
		return raw;
	}

#ifdef _WIN32
	// ------------------------------------------------------------------
	// Windows implementation (CreateProcess, no shell)
	// ------------------------------------------------------------------
	struct Process
	{
		HANDLE handle;
		int exit_code;
	};

	struct PipeStream
	{
		HANDLE handle;
	};

	struct Pipeline
	{
		std::vector<Process*> procs;
		HANDLE job;
		bool finished;
		int exit_code;
	};

	static std::string quote_win_arg(const std::string& arg)
	{
		if (arg.empty())
			return "\"\"";
		bool need_quotes = false;
		for (size_t i = 0; i < arg.size(); ++i)
		{
			if (arg[i] == ' ' || arg[i] == '\t' || arg[i] == '"')
			{
				need_quotes = true;
				break;
			}
		}
		if (!need_quotes)
			return arg;

		std::string out;
		out.reserve(arg.size() + 8);
		out.push_back('"');
		size_t backslashes = 0;
		for (size_t i = 0; i < arg.size(); ++i)
		{
			char c = arg[i];
			if (c == '\\')
			{
				++backslashes;
			}
			else if (c == '"')
			{
				out.append(backslashes * 2 + 1, '\\');
				out.push_back('"');
				backslashes = 0;
			}
			else
			{
				out.append(backslashes, '\\');
				backslashes = 0;
				out.push_back(c);
			}
		}
		out.append(backslashes * 2, '\\');
		out.push_back('"');
		return out;
	}

	static std::string build_win_command_line(const std::vector<std::string>& argv)
	{
		std::string line;
		for (size_t i = 0; i < argv.size(); ++i)
		{
			if (i)
				line.push_back(' ');
			line += quote_win_arg(argv[i]);
		}
		return line;
	}

	static HANDLE open_nul(bool for_read, bool inheritable)
	{
		SECURITY_ATTRIBUTES sa;
		sa.nLength = sizeof(sa);
		sa.lpSecurityDescriptor = NULL;
		sa.bInheritHandle = inheritable ? TRUE : FALSE;
		DWORD access = for_read ? GENERIC_READ : GENERIC_WRITE;
		HANDLE h = CreateFileA("NUL", access, FILE_SHARE_READ | FILE_SHARE_WRITE,
			inheritable ? &sa : NULL, OPEN_EXISTING, 0, NULL);
		return (h == INVALID_HANDLE_VALUE) ? NULL : h;
	}

	static HANDLE open_log_file(const char* log_path)
	{
		if (!log_path || !log_path[0])
			return open_nul(false, true);
		SECURITY_ATTRIBUTES sa;
		sa.nLength = sizeof(sa);
		sa.lpSecurityDescriptor = NULL;
		sa.bInheritHandle = TRUE;
		HANDLE h = CreateFileA(log_path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
			&sa, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (h == INVALID_HANDLE_VALUE)
			h = open_nul(false, true);
		return h;
	}

	static bool make_inheritable(HANDLE h)
	{
		if (!h || h == INVALID_HANDLE_VALUE)
			return false;
		DWORD flags = 0;
		if (!GetHandleInformation(h, &flags))
			return false;
		if (!(flags & HANDLE_FLAG_INHERIT))
			return SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) != 0;
		return true;
	}

	static Process* spawn_win(const std::vector<std::string>& argv,
		HANDLE hIn, HANDLE hOut, HANDLE hErr, bool use_handle_list)
	{
		if (argv.empty())
			return NULL;

		std::string cmdline_str = build_win_command_line(argv);
		std::vector<char> cmdline(cmdline_str.begin(), cmdline_str.end());
		cmdline.push_back('\0');

		PROCESS_INFORMATION pi;
		ZeroMemory(&pi, sizeof(pi));

		BOOL ok = FALSE;
		if (use_handle_list)
		{
			HANDLE inheritList[3] = { hIn, hOut, hErr };
			SIZE_T attrSize = 0;
			InitializeProcThreadAttributeList(NULL, 1, 0, &attrSize);
			std::vector<char> attrBuf(attrSize);
			LPPROC_THREAD_ATTRIBUTE_LIST attrs =
				(LPPROC_THREAD_ATTRIBUTE_LIST)attrBuf.data();
			if (!InitializeProcThreadAttributeList(attrs, 1, 0, &attrSize))
				return NULL;

			STARTUPINFOEXA si;
			ZeroMemory(&si, sizeof(si));
			si.StartupInfo.cb = sizeof(STARTUPINFOEXA);
			si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
			si.StartupInfo.hStdInput = hIn;
			si.StartupInfo.hStdOutput = hOut;
			si.StartupInfo.hStdError = hErr;
			si.lpAttributeList = attrs;

			BOOL attrOk = UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
				inheritList, sizeof(inheritList), NULL, NULL);
			if (attrOk)
			{
				ok = CreateProcessA(NULL, &cmdline[0], NULL, NULL, TRUE,
					CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
					NULL, NULL, &si.StartupInfo, &pi);
			}
			DeleteProcThreadAttributeList(attrs);
			if (!ok)
				return NULL;
		}
		else
		{
			STARTUPINFOA si;
			ZeroMemory(&si, sizeof(si));
			si.cb = sizeof(si);
			si.dwFlags = STARTF_USESTDHANDLES;
			si.hStdInput = hIn;
			si.hStdOutput = hOut;
			si.hStdError = hErr;
			ok = CreateProcessA(NULL, &cmdline[0], NULL, NULL, TRUE,
				CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
			if (!ok)
				return NULL;
		}

		CloseHandle(pi.hThread);
		Process* proc = new Process;
		proc->handle = pi.hProcess;
		proc->exit_code = -1;
		return proc;
	}

	ProcessResult run_capture(const std::vector<std::string>& argv)
	{
		ProcessResult result;
		PipeStream* stream = NULL;
		Process* proc = NULL;
		if (!spawn_stdout_pipe(argv, true, &stream, &proc))
			return result;
		result.started = true;

		char chunk[4096];
		for (;;)
		{
			size_t n = read_pipe(stream, chunk, sizeof(chunk));
			if (n == 0)
				break;
			result.output.append(chunk, n);
		}
		close_pipe_stream(stream);
		result.exit_code = normalize_exit_code(wait_process(proc));
		free_process(proc);
		return result;
	}

	bool spawn_stdout_pipe(const std::vector<std::string>& argv,
		bool to_null_stderr,
		PipeStream** out_stream,
		Process** out_process)
	{
		if (out_stream) *out_stream = NULL;
		if (out_process) *out_process = NULL;
		if (argv.empty())
			return false;

		SECURITY_ATTRIBUTES sa;
		sa.nLength = sizeof(sa);
		sa.lpSecurityDescriptor = NULL;
		sa.bInheritHandle = TRUE;

		HANDLE hRead = NULL, hWrite = NULL;
		if (!CreatePipe(&hRead, &hWrite, &sa, 0))
			return false;
		SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

		HANDLE hIn = open_nul(true, true);
		HANDLE hErr = NULL;
		bool closeErr = false;
		if (to_null_stderr)
		{
			hErr = open_nul(false, true);
			closeErr = true;
		}
		else
		{
			hErr = GetStdHandle(STD_ERROR_HANDLE);
			if (!make_inheritable(hErr))
			{
				hErr = open_nul(false, true);
				closeErr = true;
			}
		}

		Process* proc = NULL;
		if (hIn && hErr)
			proc = spawn_win(argv, hIn, hWrite, hErr, true);

		if (hIn) CloseHandle(hIn);
		if (closeErr && hErr) CloseHandle(hErr);
		CloseHandle(hWrite);

		if (!proc)
		{
			CloseHandle(hRead);
			return false;
		}

		PipeStream* stream = new PipeStream;
		stream->handle = hRead;
		if (out_stream) *out_stream = stream; else close_pipe_stream(stream);
		if (out_process) *out_process = proc; else { terminate_process(proc); free_process(proc); }
		return true;
	}

	size_t read_pipe(PipeStream* stream, void* buffer, size_t bytes)
	{
		if (!stream || !buffer || bytes == 0)
			return 0;
		DWORD got = 0;
		DWORD want = (bytes > 0x7fffffff) ? 0x7fffffff : (DWORD)bytes;
		if (!ReadFile(stream->handle, buffer, want, &got, NULL))
			return 0;
		return (size_t)got;
	}

	void close_pipe_stream(PipeStream* stream)
	{
		if (!stream)
			return;
		CloseHandle(stream->handle);
		delete stream;
	}

	int wait_process(Process* process)
	{
		if (!process)
			return -1;
		WaitForSingleObject(process->handle, INFINITE);
		DWORD code = 0;
		if (!GetExitCodeProcess(process->handle, &code))
			code = (DWORD)-1;
		process->exit_code = (int)code;
		return process->exit_code;
	}

	void terminate_process(Process* process)
	{
		if (!process)
			return;
		TerminateProcess(process->handle, 1);
	}

	void free_process(Process* process)
	{
		if (!process)
			return;
		CloseHandle(process->handle);
		delete process;
	}

	bool start_pipeline(const std::vector<std::vector<std::string>>& stages,
		const char* log_path,
		Pipeline** out_pipeline)
	{
		if (out_pipeline) *out_pipeline = NULL;
		if (stages.empty())
			return false;

		const size_t n = stages.size();
		HANDLE hNulIn = open_nul(true, true);
		HANDLE hNulOut = open_nul(false, true);
		HANDLE hLog = open_log_file(log_path);
		std::vector<std::array<HANDLE, 2>> pipes(n > 0 ? n - 1 : 0);
		for (size_t i = 0; i < pipes.size(); ++i)
		{
			pipes[i][0] = NULL;
			pipes[i][1] = NULL;
			SECURITY_ATTRIBUTES sa;
			sa.nLength = sizeof(sa);
			sa.lpSecurityDescriptor = NULL;
			sa.bInheritHandle = TRUE;
			if (!CreatePipe(&pipes[i][0], &pipes[i][1], &sa, 0))
			{
				for (size_t k = 0; k < i; ++k)
				{
					CloseHandle(pipes[k][0]);
					CloseHandle(pipes[k][1]);
				}
				if (hNulIn) CloseHandle(hNulIn);
				if (hNulOut) CloseHandle(hNulOut);
				if (hLog) CloseHandle(hLog);
				return false;
			}
		}

		Pipeline* pipeline = new Pipeline;
		pipeline->job = NULL;
		pipeline->finished = false;
		pipeline->exit_code = -1;

		bool ok = (hNulIn && hNulOut && hLog);
		for (size_t i = 0; ok && i < n; ++i)
		{
			HANDLE hIn = (i == 0) ? hNulIn : pipes[i - 1][0];
			HANDLE hOut = (i == n - 1) ? hNulOut : pipes[i][1];
			Process* proc = spawn_win(stages[i], hIn, hOut, hLog, true);
			if (!proc)
			{
				ok = false;
				break;
			}
			pipeline->procs.push_back(proc);
		}

		// Parent no longer needs any pipe end or shared device/log handle:
		// every child already owns its own inherited copies.
		for (size_t i = 0; i < pipes.size(); ++i)
		{
			CloseHandle(pipes[i][0]);
			CloseHandle(pipes[i][1]);
		}
		if (hNulIn) CloseHandle(hNulIn);
		if (hNulOut) CloseHandle(hNulOut);
		if (hLog) CloseHandle(hLog);

		if (!ok)
		{
			for (size_t i = 0; i < pipeline->procs.size(); ++i)
			{
				TerminateProcess(pipeline->procs[i]->handle, 1);
				WaitForSingleObject(pipeline->procs[i]->handle, 5000);
				CloseHandle(pipeline->procs[i]->handle);
				delete pipeline->procs[i];
			}
			delete pipeline;
			return false;
		}

		pipeline->job = CreateJobObjectA(NULL, NULL);
		if (pipeline->job)
		{
			JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli;
			ZeroMemory(&jeli, sizeof(jeli));
			jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
			if (!SetInformationJobObject(pipeline->job, JobObjectExtendedLimitInformation,
				&jeli, sizeof(jeli)))
			{
				CloseHandle(pipeline->job);
				pipeline->job = NULL;
			}
			else
			{
				for (size_t i = 0; i < pipeline->procs.size(); ++i)
				{
					if (!AssignProcessToJobObject(pipeline->job, pipeline->procs[i]->handle))
					{
						CloseHandle(pipeline->job);
						pipeline->job = NULL;
						break;
					}
				}
			}
		}

		if (out_pipeline) *out_pipeline = pipeline;
		return true;
	}

	bool pipeline_running(Pipeline* pipeline)
	{
		if (!pipeline || pipeline->finished)
			return false;
		bool anyRunning = false;
		for (size_t i = 0; i < pipeline->procs.size(); ++i)
		{
			DWORD wait = WaitForSingleObject(pipeline->procs[i]->handle, 0);
			if (wait == WAIT_TIMEOUT)
			{
				anyRunning = true;
			}
			else if (wait == WAIT_OBJECT_0)
			{
				DWORD code = 0;
				if (GetExitCodeProcess(pipeline->procs[i]->handle, &code))
					pipeline->procs[i]->exit_code = (int)code;
			}
		}
		if (anyRunning)
			return true;

		int code = pipeline->procs.empty() ? -1 : pipeline->procs.back()->exit_code;
		if (code == 0)
		{
			for (size_t i = 0; i < pipeline->procs.size(); ++i)
			{
				if (pipeline->procs[i]->exit_code != 0)
				{
					code = pipeline->procs[i]->exit_code;
					break;
				}
			}
		}
		pipeline->exit_code = code;
		pipeline->finished = true;
		return false;
	}

	int pipeline_exit_code(Pipeline* pipeline)
	{
		return pipeline ? pipeline->exit_code : -1;
	}

	void pipeline_terminate(Pipeline* pipeline)
	{
		if (!pipeline || pipeline->finished)
			return;
		if (pipeline->job)
		{
			// KILL_ON_JOB_CLOSE terminates the whole process tree.
			CloseHandle(pipeline->job);
			pipeline->job = NULL;
		}
		else
		{
			for (size_t i = 0; i < pipeline->procs.size(); ++i)
				TerminateProcess(pipeline->procs[i]->handle, 1);
		}
		for (size_t i = 0; i < pipeline->procs.size(); ++i)
			WaitForSingleObject(pipeline->procs[i]->handle, 5000);
		pipeline->finished = true;
		pipeline->exit_code = -1;
	}

	void pipeline_free(Pipeline* pipeline)
	{
		if (!pipeline)
			return;
		if (!pipeline->finished)
			pipeline_terminate(pipeline);
		if (pipeline->job)
		{
			CloseHandle(pipeline->job);
			pipeline->job = NULL;
		}
		for (size_t i = 0; i < pipeline->procs.size(); ++i)
		{
			CloseHandle(pipeline->procs[i]->handle);
			delete pipeline->procs[i];
		}
		delete pipeline;
	}

#else
	// ------------------------------------------------------------------
	// POSIX implementation (fork/execvp, no shell)
	// ------------------------------------------------------------------
	struct Process
	{
		pid_t pid;
		bool reaped;
		int exit_code;
	};

	struct PipeStream
	{
		int fd;
	};

	struct Pipeline
	{
		std::vector<Process*> procs;
		bool finished;
		int exit_code;
	};

	static int set_cloexec(int fd)
	{
		int flags = fcntl(fd, F_GETFD);
		if (flags < 0)
			return -1;
		return fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
	}

	static int make_pipe_cloexec(int fds[2])
	{
		if (pipe(fds) != 0)
			return -1;
		set_cloexec(fds[0]);
		set_cloexec(fds[1]);
		return 0;
	}

	static int decode_wait_status(int status)
	{
		if (WIFEXITED(status))
			return WEXITSTATUS(status);
		if (WIFSIGNALED(status))
			return 128 + WTERMSIG(status);
		return 1;
	}

	static Process* spawn_posix(const std::vector<std::string>& argv, int fdIn, int fdOut, int fdErr)
	{
		if (argv.empty())
			return NULL;
		pid_t pid = fork();
		if (pid < 0)
			return NULL;
		if (pid == 0)
		{
			if (fdIn >= 0 && dup2(fdIn, STDIN_FILENO) < 0)
				_exit(127);
			if (fdOut >= 0 && dup2(fdOut, STDOUT_FILENO) < 0)
				_exit(127);
			if (fdErr >= 0 && dup2(fdErr, STDERR_FILENO) < 0)
				_exit(127);

			std::vector<char*> args;
			args.reserve(argv.size() + 1);
			for (size_t i = 0; i < argv.size(); ++i)
				args.push_back(const_cast<char*>(argv[i].c_str()));
			args.push_back(NULL);
			execvp(args[0], args.data());
			_exit(127);
		}
		Process* proc = new Process;
		proc->pid = pid;
		proc->reaped = false;
		proc->exit_code = -1;
		return proc;
	}

	ProcessResult run_capture(const std::vector<std::string>& argv)
	{
		ProcessResult result;
		PipeStream* stream = NULL;
		Process* proc = NULL;
		if (!spawn_stdout_pipe(argv, true, &stream, &proc))
			return result;
		result.started = true;

		char chunk[4096];
		for (;;)
		{
			size_t n = read_pipe(stream, chunk, sizeof(chunk));
			if (n == 0)
				break;
			result.output.append(chunk, n);
		}
		close_pipe_stream(stream);
		result.exit_code = normalize_exit_code(wait_process(proc));
		free_process(proc);
		return result;
	}

	bool spawn_stdout_pipe(const std::vector<std::string>& argv,
		bool to_null_stderr,
		PipeStream** out_stream,
		Process** out_process)
	{
		if (out_stream) *out_stream = NULL;
		if (out_process) *out_process = NULL;
		if (argv.empty())
			return false;

		int fds[2];
		if (make_pipe_cloexec(fds) != 0)
			return false;

		int devnull_in = open("/dev/null", O_RDONLY);
		if (devnull_in < 0)
		{
			close(fds[0]);
			close(fds[1]);
			return false;
		}
		set_cloexec(devnull_in);

		int err_fd = -1;
		if (to_null_stderr)
		{
			err_fd = open("/dev/null", O_WRONLY);
			if (err_fd >= 0)
				set_cloexec(err_fd);
		}

		Process* proc = spawn_posix(argv, devnull_in, fds[1], err_fd);
		close(devnull_in);
		if (err_fd >= 0)
			close(err_fd);
		close(fds[1]);
		if (!proc)
		{
			close(fds[0]);
			return false;
		}

		PipeStream* stream = new PipeStream;
		stream->fd = fds[0];
		if (out_stream) *out_stream = stream; else close_pipe_stream(stream);
		if (out_process) *out_process = proc; else { terminate_process(proc); free_process(proc); }
		return true;
	}

	size_t read_pipe(PipeStream* stream, void* buffer, size_t bytes)
	{
		if (!stream || !buffer || bytes == 0)
			return 0;
		for (;;)
		{
			ssize_t n = ::read(stream->fd, buffer, bytes);
			if (n < 0 && errno == EINTR)
				continue;
			if (n <= 0)
				return 0;
			return (size_t)n;
		}
	}

	void close_pipe_stream(PipeStream* stream)
	{
		if (!stream)
			return;
		close(stream->fd);
		delete stream;
	}

	int wait_process(Process* process)
	{
		if (!process)
			return -1;
		if (!process->reaped)
		{
			int status = 0;
			for (;;)
			{
				pid_t got = waitpid(process->pid, &status, 0);
				if (got < 0 && errno == EINTR)
					continue;
				if (got < 0)
				{
					process->exit_code = -1;
					break;
				}
				process->exit_code = decode_wait_status(status);
				break;
			}
			process->reaped = true;
		}
		return process->exit_code;
	}

	void terminate_process(Process* process)
	{
		if (!process || process->reaped)
			return;
		kill(process->pid, SIGTERM);
	}

	void free_process(Process* process)
	{
		if (!process)
			return;
		if (!process->reaped)
		{
			kill(process->pid, SIGKILL);
			wait_process(process);
		}
		delete process;
	}

	bool start_pipeline(const std::vector<std::vector<std::string>>& stages,
		const char* log_path,
		Pipeline** out_pipeline)
	{
		if (out_pipeline) *out_pipeline = NULL;
		if (stages.empty())
			return false;

		const size_t n = stages.size();
		int nul_in = open("/dev/null", O_RDONLY);
		int nul_out = open("/dev/null", O_WRONLY);
		int log_fd = -1;
		if (log_path && log_path[0])
			log_fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
		if (log_fd < 0)
			log_fd = open("/dev/null", O_WRONLY);
		if (nul_in >= 0) set_cloexec(nul_in);
		if (nul_out >= 0) set_cloexec(nul_out);
		if (log_fd >= 0) set_cloexec(log_fd);

		std::vector<std::array<int, 2>> pipes(n > 0 ? n - 1 : 0);
		for (size_t i = 0; i < pipes.size(); ++i)
		{
			pipes[i][0] = -1;
			pipes[i][1] = -1;
		}
		bool ok = (nul_in >= 0 && nul_out >= 0 && log_fd >= 0);
		for (size_t i = 0; ok && i < pipes.size(); ++i)
		{
			if (make_pipe_cloexec(pipes[i].data()) != 0)
				ok = false;
		}

		Pipeline* pipeline = new Pipeline;
		pipeline->finished = false;
		pipeline->exit_code = -1;

		for (size_t i = 0; ok && i < n; ++i)
		{
			int fdIn = (i == 0) ? nul_in : pipes[i - 1][0];
			int fdOut = (i == n - 1) ? nul_out : pipes[i][1];
			Process* proc = spawn_posix(stages[i], fdIn, fdOut, log_fd);
			if (!proc)
			{
				ok = false;
				break;
			}
			pipeline->procs.push_back(proc);
		}

		if (nul_in >= 0) close(nul_in);
		if (nul_out >= 0) close(nul_out);
		if (log_fd >= 0) close(log_fd);
		for (size_t i = 0; i < pipes.size(); ++i)
		{
			if (pipes[i][0] >= 0)
				close(pipes[i][0]);
			if (pipes[i][1] >= 0)
				close(pipes[i][1]);
		}

		if (!ok)
		{
			for (size_t i = 0; i < pipeline->procs.size(); ++i)
			{
				kill(pipeline->procs[i]->pid, SIGTERM);
				wait_process(pipeline->procs[i]);
				delete pipeline->procs[i];
			}
			delete pipeline;
			return false;
		}

		if (out_pipeline) *out_pipeline = pipeline;
		return true;
	}

	bool pipeline_running(Pipeline* pipeline)
	{
		if (!pipeline || pipeline->finished)
			return false;
		bool anyRunning = false;
		for (size_t i = 0; i < pipeline->procs.size(); ++i)
		{
			Process* proc = pipeline->procs[i];
			if (proc->reaped)
				continue;
			int status = 0;
			pid_t got = waitpid(proc->pid, &status, WNOHANG);
			if (got == 0)
			{
				anyRunning = true;
			}
			else if (got > 0)
			{
				proc->reaped = true;
				proc->exit_code = decode_wait_status(status);
			}
			else if (errno == ECHILD)
			{
				proc->reaped = true;
			}
		}
		if (anyRunning)
			return true;

		int code = pipeline->procs.empty() ? -1 : pipeline->procs.back()->exit_code;
		if (code == 0)
		{
			for (size_t i = 0; i < pipeline->procs.size(); ++i)
			{
				if (pipeline->procs[i]->exit_code != 0)
				{
					code = pipeline->procs[i]->exit_code;
					break;
				}
			}
		}
		pipeline->exit_code = code;
		pipeline->finished = true;
		return false;
	}

	int pipeline_exit_code(Pipeline* pipeline)
	{
		return pipeline ? pipeline->exit_code : -1;
	}

	void pipeline_terminate(Pipeline* pipeline)
	{
		if (!pipeline || pipeline->finished)
			return;
		for (size_t i = 0; i < pipeline->procs.size(); ++i)
		{
			if (!pipeline->procs[i]->reaped)
				kill(pipeline->procs[i]->pid, SIGTERM);
		}
		// Give children a short grace period before SIGKILL.
		for (int attempt = 0; attempt < 50; ++attempt)
		{
			bool anyAlive = false;
			for (size_t i = 0; i < pipeline->procs.size(); ++i)
			{
				Process* proc = pipeline->procs[i];
				if (proc->reaped)
					continue;
				int status = 0;
				pid_t got = waitpid(proc->pid, &status, WNOHANG);
				if (got == 0)
					anyAlive = true;
				else
				{
					proc->reaped = true;
					if (got > 0)
						proc->exit_code = decode_wait_status(status);
				}
			}
			if (!anyAlive)
				break;
			usleep(20000);
		}
		for (size_t i = 0; i < pipeline->procs.size(); ++i)
		{
			Process* proc = pipeline->procs[i];
			if (!proc->reaped)
			{
				kill(proc->pid, SIGKILL);
				wait_process(proc);
			}
		}
		pipeline->finished = true;
		pipeline->exit_code = -1;
	}

	void pipeline_free(Pipeline* pipeline)
	{
		if (!pipeline)
			return;
		if (!pipeline->finished)
			pipeline_terminate(pipeline);
		for (size_t i = 0; i < pipeline->procs.size(); ++i)
			delete pipeline->procs[i];
		delete pipeline;
	}
#endif
}
