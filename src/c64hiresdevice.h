int gC64Palette[16]
{
		0x000000,
		0xFFFFFF,
		0x354374,
		0xBAAC7C,
		0x90487B,
		0x4F9764,
		0x853240,
		0x7ACDBF,
		0x2F5B7B,
		0x00454f,
		0x6572a3,
		0x505050,
		0x787878,
		0x8ed7a4,
		0xbd6a78,
		0x9f9f9f
};

class C64HiresDevice : public Device
{
public:

	int mOptAttribOrder;
	int mOptPaper;
	int mOptCellSize;
	int mOptWidthCells;
	int mOptHeightCells;

	virtual char *getname() { return "C64Hires"; }

	// Raw dump: 8000 bitmap + 1000 attributes, no load address (not a .prg).
	virtual const char *dumpext() { return "h64"; }


	// Spectrum format data
	unsigned char mAttributes[128 * 64 * 8 * 2]; // big enough for 8x1 attribs in 3x64 mode at 1024x512
	unsigned char mBitmap[128 * 512];
	unsigned int mAttrEpoch;

	C64HiresDevice()
	{
		mOptAttribOrder = 0;
		mOptPaper = 0;
		mOptCellSize = 0;

		mXRes = 320;
		mYRes = 200;

		mOptWidthCells = mXRes / 8;
		mOptHeightCells = mYRes / 8;

		mAttrEpoch = 0xFFFFFFFFu;
		memset(mAttributes, 0, 128 * 64 * 8 * 2);
		memset(mBitmap, 0, 128 * 512);
	}

	static int rgb_to_c64_pal(int c, int first, int count)
	{
		static short sr[16], sg[16], sb[16];
		static int idx_table[16];
		static bool ready = false;
		if (!ready)
		{
			for (int k = 0; k < 16; k++)
			{
				int p = gC64Palette[k];
				sr[k] = (short)((p >> 16) & 0xff);
				sg[k] = (short)((p >> 8) & 0xff);
				sb[k] = (short)(p & 0xff);
				idx_table[k] = k;
			}
			ready = true;
		}
		int i;
		int r = (c >> 16) & 0xff;
		int g = (c >> 8) & 0xff;
		int b = (c >> 0) & 0xff;
		int end = first + count;
		if (end > 16) end = 16;
		int start = first < 0 ? 0 : first;
		int bestkey = 0x7fffffff;
#ifdef IMG2SPEC_SSE2_PALETTE
		if (end - start >= 8)
		{
			__m128i vr = _mm_set1_epi16((short)r);
			__m128i vg = _mm_set1_epi16((short)g);
			__m128i vb = _mm_set1_epi16((short)b);
			__m128i zero = _mm_setzero_si128();
			__m128i minv = _mm_set1_epi32(0x7fffffff);
			for (i = start; i + 8 <= end; i += 8)
			{
				__m128i pr = _mm_loadu_si128((const __m128i*)(sr + i));
				__m128i pg = _mm_loadu_si128((const __m128i*)(sg + i));
				__m128i pb = _mm_loadu_si128((const __m128i*)(sb + i));
				__m128i dr = _mm_sub_epi16(vr, pr);
				__m128i dg = _mm_sub_epi16(vg, pg);
				__m128i db = _mm_sub_epi16(vb, pb);
				__m128i sqr = _mm_mullo_epi16(dr, dr);
				__m128i sqg = _mm_mullo_epi16(dg, dg);
				__m128i sqb = _mm_mullo_epi16(db, db);
				__m128i lo = _mm_add_epi32(
					_mm_add_epi32(_mm_unpacklo_epi16(sqr, zero), _mm_unpacklo_epi16(sqg, zero)),
					_mm_unpacklo_epi16(sqb, zero));
				__m128i hi = _mm_add_epi32(
					_mm_add_epi32(_mm_unpackhi_epi16(sqr, zero), _mm_unpackhi_epi16(sqg, zero)),
					_mm_unpackhi_epi16(sqb, zero));
				__m128i ilo = _mm_loadu_si128((const __m128i*)(idx_table + i));
				__m128i ihi = _mm_loadu_si128((const __m128i*)(idx_table + i + 4));
				__m128i klo = _mm_or_si128(_mm_slli_epi32(lo, 8), ilo);
				__m128i khi = _mm_or_si128(_mm_slli_epi32(hi, 8), ihi);
				__m128i m = _mm_cmplt_epi32(klo, minv);
				minv = _mm_or_si128(_mm_and_si128(m, klo), _mm_andnot_si128(m, minv));
				m = _mm_cmplt_epi32(khi, minv);
				minv = _mm_or_si128(_mm_and_si128(m, khi), _mm_andnot_si128(m, minv));
			}
			if (i > start)
			{
				int tmp[4];
				_mm_storeu_si128((__m128i*)tmp, minv);
				for (int k = 0; k < 4; k++)
					if (tmp[k] < bestkey) bestkey = tmp[k];
			}
			start = i;
		}
#endif
		for (i = start; i < end; i++)
		{
			int dr = r - sr[i];
			int dg = g - sg[i];
			int db = b - sb[i];
			int dist = dr * dr + dg * dg + db * db;
			int key = (dist << 8) | i;
			if (key < bestkey) bestkey = key;
		}
		return bestkey & 255;
	}

	virtual int estimate_rgb(int c)
	{
		return gC64Palette[rgb_to_c64_pal(c, 0, 16)] | 0xff000000;
	}

	virtual int palette_count()
	{
		return 16;
	}

	virtual int palette_entry(int i)
	{
		if (i < 0) i = 0;
		if (i > 15) i = 15;
		return gC64Palette[i];
	}

	static int pick_from_2_c64_cols(int c, int col1, int col2)
	{
		int r = (c >> 16) & 0xff;
		int g = (c >> 8) & 0xff;
		int b = (c >> 0) & 0xff;

		int s_b = (gC64Palette[col1] >> 0) & 0xff;
		int s_g = (gC64Palette[col1] >> 8) & 0xff;
		int s_r = (gC64Palette[col1] >> 16) & 0xff;

		int dist1 = (r - s_r) * (r - s_r) +
			(g - s_g) * (g - s_g) +
			(b - s_b) * (b - s_b);

		s_b = (gC64Palette[col2] >> 0) & 0xff;
		s_g = (gC64Palette[col2] >> 8) & 0xff;
		s_r = (gC64Palette[col2] >> 16) & 0xff;

		int dist2 = (r - s_r) * (r - s_r) +
			(g - s_g) * (g - s_g) +
			(b - s_b) * (b - s_b);

		if (dist1 < dist2)
			return col1;
		return col2;
	}

	virtual void filter()
	{
		int x, y, i, j;

		// Find closest colors in the speccy palette
		for (i = 0; i < gDevice->mXRes * gDevice->mYRes; i++)
		{
			gBitmapSpec[i] = rgb_to_c64_pal(gBitmapProc[i], 0, 16);
		}

		int ymax;
		int cellht;
		switch (mOptCellSize)
		{
			//case 0:
		default:
			cellht = 8;
			break;
		case 1:
			cellht = 4;
			break;
		case 2:
			cellht = 2;
			break;
		case 3:
			cellht = 1;
			break;
		}
		ymax = gDevice->mYRes / cellht;

		for (y = 0; y < ymax; y++)
		{
			for (x = 0; x < (gDevice->mXRes / 8); x++)
			{				
				int counts[16];
				for (i = 0; i < 16; i++)
					counts[i] = 0;


				for (i = 0; i < cellht; i++)
				{
					for (j = 0; j < 8; j++)
					{
						int loc = (y * cellht + i) * gDevice->mXRes + x * 8 + j;
						int r = gBitmapSpec[loc];
						counts[r]++;
					}
				}

				// Find two most common colors in cell
				int col1 = 0, col2 = 0;
				int best = 0;
				if (mOptPaper == 0)
				{
					for (i = 0; i < 16; i++)
					{
						if (counts[i] > best)
						{
							best = counts[i];
							col1 = i;
						}
					}
				}
				else
				{
					col1 = (mOptPaper - 1);
				}

				// reset count of selected color to zero so we don't pick it twice
				counts[col1] = 0;

				best = 0;
				for (i = 0; i < 16; i++)
				{
					if (counts[i] > best)
					{
						best = counts[i];
						col2 = i;
					}
				}

				if (mOptPaper == 0)
				{
					// Make the "brighter" color the ink to make bitmap pretty (if wanted)
					if (mOptAttribOrder == 0 && col2 < col1)
					{
						int tmp = col2;
						col2 = col1;
						col1 = tmp;
					}
				}

				// Final pass on cell, select which of two colors we can use
				for (i = 0; i < cellht; i++)
				{
					for (j = 0; j < 8; j++)
					{
						int loc = (y * cellht + i) * gDevice->mXRes + x * 8 + j;
						gBitmapSpec[loc] = pick_from_2_c64_cols(gBitmapProc[loc], col1, col2);
						mBitmap[(y * cellht + i) * (gDevice->mXRes / 8) + x] <<= 1;
						mBitmap[(y * cellht + i) * (gDevice->mXRes / 8) + x] |= (gBitmapSpec[loc] == col1 ? 0 : 1);
					}
				}

				// Store the cell's attribute
				mAttributes[y * (gDevice->mXRes / 8) + x] = (col2 & 0xf) | ((col1 & 0xf) << 4);
			}
		}

		// Map color indices to palette
		for (i = 0; i < gDevice->mXRes * gDevice->mYRes; i++)
		{
			gBitmapSpec[i] = gC64Palette[gBitmapSpec[i]] | 0xff000000;
		}
	}

	virtual void savescr(FILE * f)
	{
		int attrib_size_multiplier = 1 << (mOptCellSize);		
		fwrite(mBitmap, (gDevice->mXRes / 8) * gDevice->mYRes, 1, f);
		fwrite(mAttributes, (gDevice->mXRes / 8) * (gDevice->mYRes / 8) * attrib_size_multiplier, 1, f);
	}

	virtual void saveh(FILE * f)
	{		
		int attrib_size_multiplier = 1 << (mOptCellSize);
		int i, c = 0;
		for (i = 0; i < (gDevice->mXRes / 8) * gDevice->mYRes; i++)
		{
			fprintf(f, "%3u,", mBitmap[i]);
			c++;
			if (c >= 32)
			{
				fprintf(f, "\n");
				c = 0;
			}
		}
		fprintf(f, "\n\n");
		c = 0;
		for (i = 0; i < (gDevice->mXRes / 8) * (gDevice->mYRes / 8) * attrib_size_multiplier; i++)
		{
			fprintf(f, "%3u%s", mAttributes[i], i != ((gDevice->mXRes / 8) * (gDevice->mYRes / 8) * attrib_size_multiplier) - 1 ? "," : "");
			c++;
			if (c >= 32)
			{
				fprintf(f, "\n");
				c = 0;
			}
		}
	}

	virtual void saveinc(FILE * f)
	{		
		int attrib_size_multiplier = 1 << (mOptCellSize);
		int i;
		for (i = 0; i < (gDevice->mYRes / 8) * gDevice->mYRes; i++)
		{
			fprintf(f, "\t.db #0x%02x\n", mBitmap[i]);
		}
		fprintf(f, "\n\n");
		for (i = 0; i < (gDevice->mXRes / 8) * (gDevice->mYRes / 8) * attrib_size_multiplier; i++)
		{
			fprintf(f, "\t.db #0x%02x\n", mAttributes[i]);
		}
	}

	virtual void attr_bitm()
	{
		if (mAttrEpoch != gImageEpoch)
		{
		mAttrEpoch = gImageEpoch;
		int cellht;
		switch (mOptCellSize)
		{
			//case 0:
		default:
			cellht = 8;
			break;
		case 1:
			cellht = 4;
			break;
		case 2:
			cellht = 2;
			break;
		case 3:
			cellht = 1;
			break;
		}

		int i, j;
		for (i = 0; i < gDevice->mYRes; i++)
		{
			for (j = 0; j < gDevice->mXRes; j++)
			{
				int fg, bg;

				int attr = mAttributes[(i / cellht) * (gDevice->mXRes / 8) + j / 8];
				fg = gC64Palette[((attr >> 0) & 0xf)] | 0xff000000;
				bg = gC64Palette[((attr >> 4) & 0xf)] | 0xff000000;

				gBitmapAttr[i * gDevice->mXRes + j] = (j % 8 < (((8 - cellht) / 2) + i % cellht)) ? fg : bg;
				gBitmapBitm[i * gDevice->mXRes + j] = (mBitmap[(i)* (gDevice->mXRes / 8) + j / 8] & (1 << (7 - (j % 8)))) ? 0xffc0c0c0 : 0xff000000;
			}
		}
		update_texture(gTextureAttr, gBitmapAttr);
		update_texture(gTextureBitm, gBitmapBitm);
		}

		ImVec2 picsize((float)gDevice->mXRes, (float)gDevice->mYRes);
		ImGui::Image((ImTextureID)gTextureAttr, picsize, ImVec2(0, 0), ImVec2(gDevice->mXRes / 1024.0f, gDevice->mYRes / 512.0f)); ImGui::SameLine(); ImGui::Text(" "); ImGui::SameLine();
		ImGui::Image((ImTextureID)gTextureBitm, picsize, ImVec2(0, 0), ImVec2(gDevice->mXRes / 1024.0f, gDevice->mYRes / 512.0f)); ImGui::SameLine(); ImGui::Text(" ");
	}

	virtual void options()
	{
		if (ImGui::Combo("Attribute order", &mOptAttribOrder, "Make bitmap pretty\0Make bitmap compressable\0")) gDirty = 1;
		if (ImGui::Combo("Paper attribute", &mOptPaper, 
			"Optimal (calculate)\0"
			"Black (0)\0"
			"White (1)\0"
			"Red (2)\0"
			"Cyan (3)\0"
			"Purple (4)\0"
			"Green (5)\0"
			"Blue (6)\0"
			"Yellow (7)\0"
			"Orange (8)\0"
			"Brown (9)\0"
			"Light red (10)\0"
			"Dark grey (11)\0"
			"Grey (12)\0"
			"Light green (13)\0"
			"Light blue (14)\0"
			"Light grey (15)\0")) gDirty = 1;
		if (ImGui::Combo("Attribute cell size", &mOptCellSize, "8x8 (standard)\08x4 (bicolor)\08x2\08x1\0")) { gDirty = 1; mOptHeightCells = mXRes / (8 >> mOptCellSize); mXRes = mOptHeightCells * (8 >> mOptCellSize); gDirtyPic = 1; }
		if (ImGui::SliderInt("Bitmap width in cells", &mOptWidthCells, 1, 1028 / 8)) { gDirty = 1; gDirtyPic = 1; mXRes = mOptWidthCells * 8; }
		if (ImGui::SliderInt("Bitmap height in cells", &mOptHeightCells, 1, 512 / (8 >> mOptCellSize))) { gDirty = 1; gDirtyPic = 1; mYRes = mOptHeightCells * (8 >> mOptCellSize); }
	}

	virtual int cell_height()
	{
		int cs = mOptCellSize;
		if (cs < 0) cs = 0;
		if (cs > 3) cs = 3;
		return 8 >> cs;
	}

	virtual void zoomed(int aWhich)
	{
		int tex;
		switch (aWhich)
		{
		default: //case 0:
			tex = gTextureSpec;
			break;
		case 1:
			tex = gTextureProc;
			break;
		case 2:
			tex = gTextureOrig;
			break;
		}

		if (gOptZoomStyle == 1)
		{
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(1, 1));
			int i, j;
			int cellht = 8 >> mOptCellSize;
			int ymax = (gDevice->mYRes / 8) << mOptCellSize;
			for (i = 0; i < ymax; i++)
			{
				for (j = 0; j < (gDevice->mXRes / 8); j++)
				{
					ImGui::Image(
						(ImTextureID)tex,
						ImVec2(8.0f * gOptZoom, (float)cellht * gOptZoom),
						ImVec2((8 / 1024.0f) * (j + 0), (cellht / (float)gDevice->mYRes) * (i + 0) * (gDevice->mYRes / 512.0f)),
						ImVec2((8 / 1024.0f) * (j + 1), (cellht / (float)gDevice->mYRes) * (i + 1) * (gDevice->mYRes / 512.0f)));

					if (ImGui::IsItemHovered())
					{
						gHoverCellX = j;
						gHoverCellY = i;
						gHoverView = aWhich;
					}
					if (j != (gDevice->mXRes / 8) - 1)
					{
						ImGui::SameLine();
					}
				}
			}
			ImGui::PopStyleVar();
		}
		else
		{
			ImGui::Image(
				(ImTextureID)tex,
				ImVec2((float)gDevice->mXRes * gOptZoom,
				(float)gDevice->mYRes * gOptZoom),
				ImVec2(0, 0),
				ImVec2(gDevice->mXRes / 1024.0f, gDevice->mYRes / 512.0f));
		}
	}

	virtual void writeOptions(JSON_Object *root)
	{
#define WRITECONFIG(x) json_object_dotset_number(root, "Device." #x, x);
		WRITECONFIG(mOptAttribOrder);
		WRITECONFIG(mOptPaper);
		WRITECONFIG(mOptCellSize);
		WRITECONFIG(mOptWidthCells);
		WRITECONFIG(mOptHeightCells);
#undef WRITECONFIG
	}

	virtual void readOptions(JSON_Object *root)
	{
#define READCONFIG(x) if (json_object_dotget_value(root, "Device." #x) != NULL) x = json_object_dotget_number(root, "Device." #x);
#pragma warning(disable:4244; disable:4800)
		READCONFIG(mOptAttribOrder);
		READCONFIG(mOptPaper);
		READCONFIG(mOptCellSize);
		READCONFIG(mOptWidthCells);
		READCONFIG(mOptHeightCells);
#pragma warning(default:4244; default:4800)
#undef READCONFIG

		mXRes = mOptWidthCells * 8;
		mYRes = mOptHeightCells * (8 >> mOptCellSize);

		gDirty = 1;
		gDirtyPic = 1;
	}
};