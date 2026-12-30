// dither_gallery.h — pattern gallery with live thumbnails for Ordered Dither
// and Error Diffusion Dither (M5). Builds a small atlas texture by running each
// libdither kernel on a 64x40 grayscale ramp with the current device palette
// and comparison mode; the modifier UI draws clickable preview cells from it.
#pragma once

#include <stdio.h>
#include <string.h>
#include "dither_bridge.h"

struct LDGalleryCache
{
	int kind;
	int compare;
	int palCount;
	char devName[32];
	int count;
	int cols;
	int rows;
	int varStep;
	int gradSize;
	float gradA, gradB, gradC;
	GLuint tex;
};

static LDGalleryCache g_ldGalleryCache[3];

static const char *LD_GalleryMonoName(int idx)
{
	static const char *names[] = {
		"Threshold", "Grid", "Pattern", "Dot Diffusion", "Dot Lippens",
		"Variable Error Diffusion", "DBS", "Kallebach", "Riemersma",
		"Error Diffusion", "Ordered"
	};
	return (idx >= 0 && idx < 11) ? names[idx] : "?";
}

static const char *LD_GalleryPatternName(int kind, int idx)
{
	if (kind == 0)
		return (idx >= 0 && idx < LD_ORDERED_COUNT) ? LD_ORDERED[idx].name : "?";
	if (kind == 1)
		return (idx >= 0 && idx < LD_ERRDIFF_COUNT) ? LD_ERRDIFF[idx].name : "?";
	return LD_GalleryMonoName(idx);
}

static void LD_GalleryBuildMono(LDGalleryCache *c, unsigned char *pixels, int atlasW)
{
	const int cellW = 64, cellH = 40;
	DitherImage *img = DitherImage_new(cellW, cellH);
	if (!img) return;
	for (int y = 0; y < cellH; y++)
		for (int x = 0; x < cellW; x++)
		{
			int v = (x * 255) / (cellW - 1);
			DitherImage_set_pixel(img, x, y, v, v, v, false);
		}
	uint8_t *out = (uint8_t *)malloc((size_t)cellW * cellH);
	if (!out) { DitherImage_free(img); return; }
	for (int fam = 0; fam < 11; fam++)
	{
		memset(out, 0, (size_t)cellW * cellH);
		dither_rng_seed(1);
		switch (fam)
		{
		case 0: threshold_dither(img, 0.5, 0.0f, out); break;
		case 1: grid_dither(img, 4, 4, 0, false, out); break;
		case 2: {
			TilePattern *p = LD_PATTERNS[0]();
			pattern_dither(img, p, out);
			TilePattern_free(p);
			break;
		}
		case 3: {
			DotDiffusionMatrix *d = LD_DOTDIFFS[0]();
			DotClassMatrix *cm = LD_DOTCLASS[1]();
			dot_diffusion_dither(img, d, cm, out);
			DotDiffusionMatrix_free(d);
			DotClassMatrix_free(cm);
			break;
		}
		case 4: {
			DotClassMatrix *cm = get_dotlippens_class_matrix();
			DotLippensCoefficients *k = LD_LIPPENS[0]();
			dotlippens_dither(img, cm, k, out);
			DotClassMatrix_free(cm);
			DotLippensCoefficients_free(k);
			break;
		}
		case 5: variable_error_diffusion_dither(img, Ostromoukhov, true, out); break;
		case 6: dbs_dither(img, 0, out); break;
		case 7: kallebach_dither(img, false, out); break;
		case 8: {
			RiemersmaCurve *cv = LD_CURVES[0]();
			riemersma_dither(img, cv, false, out);
			RiemersmaCurve_free(cv);
			break;
		}
		case 9: {
			ErrorDiffusionMatrix *m = LD_ERRDIFF[0].fn();
			error_diffusion_dither(img, m, true, 0.0, out);
			ErrorDiffusionMatrix_free(m);
			break;
		}
		default: {
			OrderedDitherMatrix *m = LD_GetOrdered(3, 30, 8, 0.5, 0.5, 50.0);
			ordered_dither(img, m, 0.0, out);
			OrderedDitherMatrix_free(m);
			break;
		}
		}
		int cx = (fam % c->cols) * cellW;
		int cy = (fam / c->cols) * cellH;
		for (int y = 0; y < cellH; y++)
		{
			for (int x = 0; x < cellW; x++)
			{
				unsigned char v = out[y * cellW + x] ? 255 : 0;
				unsigned char *p = pixels + (((size_t)(cy + y) * atlasW + (cx + x)) * 4);
				p[0] = v; p[1] = v; p[2] = v; p[3] = 255;
			}
		}
	}
	free(out);
	DitherImage_free(img);
}

static void LD_GalleryBuild(int kind, int compare, int varStep, int gradSize, float ga, float gb, float gc)
{
	LDGalleryCache *c = &g_ldGalleryCache[kind];
	if (c->tex)
	{
		glDeleteTextures(1, &c->tex);
		c->tex = 0;
	}
	memset(c, 0, sizeof(*c));
	c->kind = kind;
	c->compare = compare;
	c->varStep = varStep;
	c->gradSize = gradSize;
	c->gradA = ga; c->gradB = gb; c->gradC = gc;
	c->palCount = gDevice ? gDevice->palette_count() : 0;
	strncpy(c->devName, gDevice ? gDevice->getname() : "", sizeof(c->devName) - 1);
	c->count = (kind == 0) ? LD_ORDERED_COUNT : (kind == 1) ? LD_ERRDIFF_COUNT : 11;
	c->cols = (kind == 0) ? 6 : (kind == 1) ? 5 : 4;
	c->rows = (c->count + c->cols - 1) / c->cols;

	const int cellW = 64, cellH = 40;
	const int atlasW = c->cols * cellW;
	const int atlasH = c->rows * cellH;
	unsigned char *pixels = (unsigned char *)calloc((size_t)atlasW * atlasH * 4, 1);
	if (!pixels) return;

	if (kind == 2)
	{
		LD_GalleryBuildMono(c, pixels, atlasW);
	}
	else
	{
	ColorImage *img = ColorImage_new(cellW, cellH);
	if (!img) { free(pixels); return; }
	for (int y = 0; y < cellH; y++)
		for (int x = 0; x < cellW; x++)
		{
			int v = (x * 255) / (cellW - 1);
			ColorImage_set_rgb(img, (size_t)(y * cellW + x), (uint8_t)v, (uint8_t)v, (uint8_t)v, 255);
		}

	CachedPalette *pal = 0;
	char devName[64] = {0};
	int palCount = -1, palMode = -1;
	LD_EnsurePalette(pal, devName, 64, palCount, palMode, gDevice, compare);

	int *out = (int *)malloc((size_t)cellW * cellH * sizeof(int));
	if (out)
	{
		for (int i = 0; i < c->count; i++)
		{
			memset(out, 0, (size_t)cellW * cellH * sizeof(int));
			if (kind == 0)
			{
				OrderedDitherMatrix *m = LD_GetOrdered(i, varStep, gradSize, ga, gb, gc);
				if (m)
				{
					ordered_dither_color(img, pal, m, out);
					OrderedDitherMatrix_free(m);
				}
			}
			else
			{
				ErrorDiffusionMatrix *m = LD_ERRDIFF[i].fn();
				if (m)
				{
					error_diffusion_dither_color(img, m, pal, false, out);
					ErrorDiffusionMatrix_free(m);
				}
			}
			int cx = (i % c->cols) * cellW;
			int cy = (i / c->cols) * cellH;
			for (int y = 0; y < cellH; y++)
			{
				for (int x = 0; x < cellW; x++)
				{
					int idx = out[y * cellW + x];
					int col = gDevice->palette_entry(idx);
					unsigned char *p = pixels + (((size_t)(cy + y) * atlasW + (cx + x)) * 4);
					p[0] = (unsigned char)(col & 0xff);
					p[1] = (unsigned char)((col >> 8) & 0xff);
					p[2] = (unsigned char)((col >> 16) & 0xff);
					p[3] = 255;
				}
			}
		}
		free(out);
	}

	LD_FreePalette(pal);
	ColorImage_free(img);
	}

	GLuint tex = 0;
	glGenTextures(1, &tex);
	if (tex)
	{
		glBindTexture(GL_TEXTURE_2D, tex);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, atlasW, atlasH, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
		c->tex = tex;
	}
	free(pixels);
}

// Draws the gallery grid; returns true and writes *value when a cell is clicked.
static bool LD_PatternGallery(int kind, int *value, int compare,
	int varStep = 30, int gradSize = 8, float ga = 0.5f, float gb = 0.5f, float gc = 50.0f)
{
	if (!gDevice) return false;
	LDGalleryCache *c = &g_ldGalleryCache[kind];
	bool paramChanged = (kind == 0) && (c->varStep != varStep || c->gradSize != gradSize ||
		c->gradA != ga || c->gradB != gb || c->gradC != gc);
	if (c->tex == 0 || c->kind != kind || c->compare != compare || paramChanged ||
		(kind != 2 && (c->palCount != gDevice->palette_count() ||
		strncmp(c->devName, gDevice->getname(), sizeof(c->devName)) != 0)))
		LD_GalleryBuild(kind, compare, varStep, gradSize, ga, gb, gc);
	if (!c->tex) return false;

	const float cellW = 64.0f, cellH = 40.0f;
	const float atlasW = (float)(c->cols * 64);
	const float atlasH = (float)(c->rows * 40);
	bool changed = false;
	ImDrawList *dl = ImGui::GetWindowDrawList();
	for (int i = 0; i < c->count; i++)
	{
		if ((i % c->cols) != 0)
			ImGui::SameLine();
		int cx = i % c->cols;
		int cy = i / c->cols;
		ImVec2 uv0((float)(cx * 64) / atlasW, (float)(cy * 40) / atlasH);
		ImVec2 uv1((float)((cx + 1) * 64) / atlasW, (float)((cy + 1) * 40) / atlasH);
		char sid[32];
		snprintf(sid, sizeof(sid), "##gal%d", i);
		if (ImGui::ImageButton(sid, (ImTextureID)c->tex, ImVec2(cellW, cellH), uv0, uv1))
		{
			*value = i;
			changed = true;
		}
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", LD_GalleryPatternName(kind, i));
		if (i == *value)
		{
			ImVec2 mn = ImGui::GetItemRectMin();
			ImVec2 mx = ImGui::GetItemRectMax();
			dl->AddRect(mn, mx, 0xFFFFD040, 0.0f, 0, 2.0f);
		}
	}
	return changed;
}
