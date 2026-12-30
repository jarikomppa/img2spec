// convert.h — pixel format and colour conversions shared by the image
// pipeline, one-shot CLI and pipe mode. Pure functions, no globals.
#pragma once

namespace core
{
	int float_to_color(float r, float g, float b);
	int mix_color(int a, int b);

	// Bitmap layout used by the processing buffers: 0xAARRGGBB (opaque).
	void bitmap_to_float(int pixel_count, const unsigned int* bitmap, float* out_rgb);
	void float_to_bitmap(int pixel_count, const float* in_rgb, unsigned int* bitmap);

	// Pipe/Decode buffers store RGB24 bytes; source buffers store
	// 0xAABBGGRR words (the historical byte order used by the GUI bitmaps).
	void rgb24_to_word(int pixel_count, const unsigned char* rgb, unsigned int* out_words);

	// Device output word (0xAARRGGBB) -> RGBA byte order written to stdout.
	void words_to_rgba_bytes(int pixel_count, const unsigned int* words, unsigned char* out_rgba);
}
