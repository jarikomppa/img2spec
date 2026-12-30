#include "platform.h"

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#else
#include <unistd.h>
#include <limits.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace platform
{
	std::string get_cwd()
	{
#ifdef _WIN32
		DWORD size = GetCurrentDirectoryA(0, NULL);
		if (size == 0)
			return std::string();
		std::string buf(size, '\0');
		DWORD written = GetCurrentDirectoryA(size, &buf[0]);
		if (written == 0)
			return std::string();
		buf.resize(written);
		return buf;
#else
		char buf[PATH_MAX];
		if (getcwd(buf, sizeof(buf)))
			return std::string(buf);
		return std::string();
#endif
	}

	bool file_exists(const std::string& path)
	{
		std::error_code ec;
		return std::filesystem::exists(std::filesystem::u8path(path), ec);
	}

	bool ensure_dir(const std::string& path)
	{
		if (path.empty())
			return false;
		std::error_code ec;
		std::filesystem::create_directories(std::filesystem::u8path(path), ec);
		return std::filesystem::is_directory(std::filesystem::u8path(path), ec);
	}

	bool remove_file(const std::string& path)
	{
		std::error_code ec;
		return std::filesystem::remove(std::filesystem::u8path(path), ec);
	}

	void remove_dir_files(const std::string& dir)
	{
		std::error_code ec;
		std::filesystem::path root = std::filesystem::u8path(dir);
		if (!std::filesystem::is_directory(root, ec))
			return;
		for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
		{
			std::error_code entryEc;
			if (it->is_regular_file(entryEc))
				std::filesystem::remove(it->path(), entryEc);
		}
		std::filesystem::remove(root, ec);
	}

	std::string user_config_dir()
	{
		const char *overrideDir = getenv("IMG2SPEC_CONFIG_DIR");
		if (overrideDir && overrideDir[0])
		{
			if (ensure_dir(overrideDir))
				return std::string(overrideDir);
		}
		std::string dir;
#ifdef _WIN32
		const char *appdata = getenv("APPDATA");
		if (appdata && appdata[0])
			dir = path_join(appdata, "img2spec");
		else
			dir = path_join(get_cwd(), "img2spec");
#elif defined(__APPLE__)
		const char *home = getenv("HOME");
		if (home && home[0])
			dir = path_join(home, "Library/Application Support/img2spec");
		else
			dir = path_join(get_cwd(), "img2spec");
#else
		const char *xdg = getenv("XDG_CONFIG_HOME");
		const char *home = getenv("HOME");
		if (xdg && xdg[0])
			dir = path_join(xdg, "img2spec");
		else if (home && home[0])
			dir = path_join(path_join(home, ".config"), "img2spec");
		else
			dir = path_join(get_cwd(), "img2spec");
#endif
		if (ensure_dir(dir))
			return dir;
		return get_cwd();
	}

	std::string self_executable_path()
	{
#ifdef _WIN32
		std::string buf(MAX_PATH, '\0');
		for (;;)
		{
			DWORD n = GetModuleFileNameA(NULL, &buf[0], (DWORD)buf.size());
			if (n == 0)
				return std::string();
			if (n < buf.size())
			{
				buf.resize(n);
				return buf;
			}
			buf.resize(buf.size() * 2);
		}
#elif defined(__APPLE__)
		uint32_t size = 0;
		_NSGetExecutablePath(NULL, &size);
		if (size == 0)
			return std::string();
		std::string buf(size, '\0');
		if (_NSGetExecutablePath(&buf[0], &size) != 0)
			return std::string();
		buf.resize(std::char_traits<char>::length(buf.c_str()));
		std::error_code ec;
		std::filesystem::path canonical = std::filesystem::weakly_canonical(std::filesystem::u8path(buf), ec);
		return ec ? buf : canonical.string();
#else
		char buf[PATH_MAX];
		ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
		if (n <= 0)
			return std::string();
		buf[n] = '\0';
		return std::string(buf);
#endif
	}

	void sleep_ms(int ms)
	{
		if (ms <= 0)
			return;
#ifdef _WIN32
		Sleep((DWORD)ms);
#else
		usleep((useconds_t)ms * 1000);
#endif
	}

	void set_binary_stdio()
	{
#ifdef _WIN32
		_setmode(_fileno(stdin), _O_BINARY);
		_setmode(_fileno(stdout), _O_BINARY);
#endif
	}

	std::string path_join(const std::string& a, const std::string& b)
	{
		if (a.empty())
			return b;
		if (b.empty())
			return a;
		char last = a[a.size() - 1];
		if (last == '/' || last == '\\')
			return a + b;
#ifdef _WIN32
		return a + "\\" + b;
#else
		return a + "/" + b;
#endif
	}

	std::string path_basename(const std::string& path)
	{
		size_t pos = path.find_last_of("/\\");
		if (pos == std::string::npos)
			return path;
		return path.substr(pos + 1);
	}

	std::string path_extension_lower(const std::string& path)
	{
		size_t slash = path.find_last_of("/\\");
		size_t dot = path.find_last_of('.');
		if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
			return std::string();
		std::string ext = path.substr(dot);
		for (size_t i = 0; i < ext.size(); ++i)
			ext[i] = (char)std::tolower((unsigned char)ext[i]);
		return ext;
	}
}
