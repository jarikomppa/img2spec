// cli.h — command-line parsing for the one-shot CLI, pipe mode and options.
#pragma once

#include <string>
#include <vector>

namespace core
{
	enum ExportKind
	{
		EXPORT_NONE = 0,
		EXPORT_PNG = 1,
		EXPORT_HEADER = 2,
		EXPORT_INCLUDE = 3,
		EXPORT_SCR = 4
	};

	struct CliOptions
	{
		bool pipe_mode;
		int pipe_width;
		int pipe_height;
		std::string keys_path;
		std::string dump_scr_dir;
		std::string dump_png_dir;
		bool interpolate;
		int export_kind;
		std::string export_path;
		std::string batch_in;
		std::string batch_out;
		std::string batch_format;
		bool batch_stdin;
		bool batch_recursive;
		std::string preset_path;
		std::vector<std::string> positional;

		CliOptions()
			: pipe_mode(false), pipe_width(0), pipe_height(0),
			  interpolate(false), export_kind(EXPORT_NONE),
			  batch_format("png"), batch_stdin(false), batch_recursive(false)
		{
		}
	};

	// Parses argv[1..argc-1]. Keeps the historical semantics:
	//  * only the last -p/-h/-i/-s flag wins;
	//  * the argument following an export flag is its output path;
	//  * unknown long options are ignored;
	//  * non-option arguments are collected as positional file paths.
	CliOptions parse_cli(int argc, char** argv);
}
