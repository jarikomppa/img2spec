class Device
{
public:
	virtual ~Device()
	{
		gDirty = 1;
		gDirtyPic = 1;
	}
	int mXRes;
	int mYRes;
	virtual void filter() = 0;
	virtual int estimate_rgb(int c) = 0;
	// Fixed target palette for libdither color dithering (dither_bridge.h).
	// Returns 0xRRGGBB entry i (no alpha); count via palette_count().
	virtual int palette_count() = 0;
	virtual int palette_entry(int i) = 0;
	virtual void savescr(FILE * f) = 0;
	// File extension for per-frame raw dumps in video export (temp/scr).
	// Default "scr" covers ZX Spectrum family; devices with a different
	// on-disk layout override it (ZX3x64 -> "3sc", C64Hires -> "h64", ...).
	virtual const char *dumpext() { return "scr"; }
	virtual void saveh(FILE * f) = 0;
	virtual void saveinc(FILE * f) = 0;
	virtual void attr_bitm() = 0;
	virtual void options() = 0;
	virtual void zoomed(int aWhich) = 0;
	// Height in pixels of an attribute cell (8 / 4 / 2 / 1 depending on device
	// options). Used by the cell inspector and hover tracking.
	virtual int cell_height() { return 8; }
	// Cell inspector text (M5): describes the cell/pixel under the cursor in a
	// zoomed view. Devices with attributes override it with attr details.
	virtual void cell_inspect(int cellX, int cellY, int view, char *out, size_t cap)
	{
		const char *vname = (view == 0) ? "Result" : (view == 1) ? "Modified" : (view == 2) ? "Original" : "-";
		if (!out || cap == 0) return;
		int cellht = cell_height();
		if (cellht < 1) cellht = 8;
		if (cellX < 0 || cellY < 0 || cellX * 8 >= mXRes || cellY * cellht >= mYRes)
		{
			snprintf(out, cap, "Device: %s (%dx%d)\nHover a cell in a zoomed view",
				getname(), mXRes, mYRes);
			return;
		}
		int px = cellX * 8 + 4;
		int py = cellY * cellht + cellht / 2;
		if (px >= mXRes) px = mXRes - 1;
		if (py >= mYRes) py = mYRes - 1;
		unsigned int idx = (unsigned int)(py * mXRes + px);
		unsigned int cs = gBitmapSpec ? gBitmapSpec[idx] : 0;
		unsigned int cm = gBitmapProc ? gBitmapProc[idx] : 0;
		unsigned int co = gBitmapOrig ? gBitmapOrig[idx] : 0;
#define LD_RGB(w) ((((w) & 0xff) << 16) | ((w) & 0xff00) | (((w) >> 16) & 0xff))
		snprintf(out, cap,
			"Device: %s (%dx%d)\nCell %d,%d  Pixel %d,%d  View: %s\nResult #%06X  Modified #%06X  Original #%06X",
			getname(), mXRes, mYRes, cellX, cellY, px, py, vname,
			LD_RGB(cs) & 0xffffff, LD_RGB(cm) & 0xffffff, LD_RGB(co) & 0xffffff);
#undef LD_RGB
	}
	virtual void writeOptions(JSON_Object *root) = 0;
	virtual void readOptions(JSON_Object *root) = 0;
	virtual char *getname() = 0;
};