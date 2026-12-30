// platform.h — small cross-platform system/filesystem helpers.
// Keeps OS-specific calls (cwd, directories, executable path, sleep, binary
// stdio) out of the application and video layers.
#pragma once

#include <string>

namespace platform
{
	std::string get_cwd();
	bool file_exists(const std::string& path);
	// Creates a directory and any missing parents; returns true if the
	// directory exists after the call.
	bool ensure_dir(const std::string& path);
	bool remove_file(const std::string& path);
	// Removes all regular files inside dir (non-recursive) and then removes
	// the directory itself. Missing directories are ignored.
	void remove_dir_files(const std::string& dir);
	// Per-user configuration directory for presets/autosave/imgui.ini/crash log
	// (IMG2SPEC_CONFIG_DIR override; %APPDATA%\img2spec; ~/.config/img2spec;
	// ~/Library/Application Support/img2spec). Falls back to cwd if it cannot
	// be created.
	std::string user_config_dir();
	std::string self_executable_path();
	void sleep_ms(int ms);
	// Switches stdin/stdout to binary mode on platforms that need it.
	void set_binary_stdio();

	std::string path_join(const std::string& a, const std::string& b);
	std::string path_basename(const std::string& path);
	std::string path_extension_lower(const std::string& path);
}
