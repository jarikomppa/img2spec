#include "convert.h"

namespace core
{
	int float_to_color(float aR, float aG, float aB)
	{
		aR = (aR < 0) ? 0 : (aR > 1) ? 1 : aR;
		aG = (aG < 0) ? 0 : (aG > 1) ? 1 : aG;
		aB = (aB < 0) ? 0 : (aB > 1) ? 1 : aB;

		// Inputs are clamped to [0,1] above, so truncation equals floor() here (2.2)
		return ((int)(aR * 255) << 16) |
			   ((int)(aG * 255) << 8) |
			   ((int)(aB * 255) << 0);
	}

	int mix_color(int a, int b)
	{
		int red = (((a >> 0) & 0xff) + ((b >> 0) & 0xff)) / 2;
		int green = (((a >> 8) & 0xff) + ((b >> 8) & 0xff)) / 2;
		int blue = (((a >> 16) & 0xff) + ((b >> 16) & 0xff)) / 2;
		return ((red << 0) | (green << 8) | (blue << 16));
	}

	void bitmap_to_float(int pixel_count, const unsigned int* bitmap, float* out_rgb)
	{
		for (int i = 0; i < pixel_count; ++i)
		{
			int c = (int)bitmap[i];
			int r = (c >> 16) & 0xff;
			int g = (c >> 8) & 0xff;
			int b = (c >> 0) & 0xff;

			out_rgb[i * 3 + 0] = r * (1.0f / 255.0f);
			out_rgb[i * 3 + 1] = g * (1.0f / 255.0f);
			out_rgb[i * 3 + 2] = b * (1.0f / 255.0f);
		}
	}

	void float_to_bitmap(int pixel_count, const float* in_rgb, unsigned int* bitmap)
	{
		for (int i = 0; i < pixel_count; ++i)
		{
			float r = in_rgb[i * 3 + 0];
			float g = in_rgb[i * 3 + 1];
			float b = in_rgb[i * 3 + 2];
			bitmap[i] = (unsigned int)(float_to_color(r, g, b) | 0xff000000);
		}
	}

	void rgb24_to_word(int pixel_count, const unsigned char* rgb, unsigned int* out_words)
	{
		for (int i = 0; i < pixel_count; ++i)
		{
			int r = rgb[i * 3 + 0];
			int g = rgb[i * 3 + 1];
			int b = rgb[i * 3 + 2];
			out_words[i] = (unsigned int)(r | (g << 8) | (b << 16) | 0xff000000);
		}
	}

	void words_to_rgba_bytes(int pixel_count, const unsigned int* words, unsigned char* out_rgba)
	{
		for (int i = 0; i < pixel_count; ++i)
		{
			unsigned int c = words[i];
			out_rgba[i * 4 + 0] = (unsigned char)(c & 0xff);
			out_rgba[i * 4 + 1] = (unsigned char)((c >> 8) & 0xff);
			out_rgba[i * 4 + 2] = (unsigned char)((c >> 16) & 0xff);
			out_rgba[i * 4 + 3] = 0xff;
		}
	}
}
