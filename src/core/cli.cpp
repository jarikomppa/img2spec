#include "cli.h"

#include <cstdlib>
#include <cstring>

namespace core
{
	CliOptions parse_cli(int argc, char** argv)
	{
		CliOptions opts;
		for (int i = 1; i < argc; ++i)
		{
			const char* arg = argv[i];
			if (!arg)
				continue;
			if (arg[0] == '-')
			{
				if (arg[1] == '-' && arg[2] != 0)
				{
					const char* name = arg + 2;
					if (strcmp(name, "pipe") == 0)
						opts.pipe_mode = true;
					else if (strcmp(name, "width") == 0 && i + 1 < argc)
						opts.pipe_width = atoi(argv[++i]);
					else if (strcmp(name, "height") == 0 && i + 1 < argc)
						opts.pipe_height = atoi(argv[++i]);
					else if (strcmp(name, "keys") == 0 && i + 1 < argc)
						opts.keys_path = argv[++i];
					else if (strcmp(name, "dump-scr") == 0 && i + 1 < argc)
						opts.dump_scr_dir = argv[++i];
					else if (strcmp(name, "dump-png") == 0 && i + 1 < argc)
						opts.dump_png_dir = argv[++i];
					else if (strcmp(name, "interpolate") == 0)
						opts.interpolate = true;
					continue;
				}

				switch (arg[1])
				{
				case 'p': opts.export_kind = EXPORT_PNG; break;
				case 'h': opts.export_kind = EXPORT_HEADER; break;
				case 'i': opts.export_kind = EXPORT_INCLUDE; break;
				case 's': opts.export_kind = EXPORT_SCR; break;
				}
				if (i + 1 < argc)
					opts.export_path = argv[++i];
				else
					opts.export_path.clear();
			}
			else
			{
				opts.positional.push_back(arg);
			}
		}
		return opts;
	}
}
