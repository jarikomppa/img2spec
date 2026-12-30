class MinmaxModifier : public Modifier
{
public:
	float mV;
	int mAreaX, mAreaY;
	bool mMin;
	bool mRounded;
	int mOnce;
	float *mBuf;  // pre-allocated working buffer (2.1)
	int mBufSize;

	virtual char *getname() { return "MinMax"; }


	virtual void serialize(JSON_Object * root)
	{
		SERIALIZE(mV);
		SERIALIZE(mAreaX);
		SERIALIZE(mAreaY);
		SERIALIZE(mMin);
		SERIALIZE(mRounded);
	}

	virtual void deserialize(JSON_Object * root)
	{
#pragma warning(disable:4244; disable:4800)
		DESERIALIZE(mV);
		DESERIALIZE(mAreaX);
		DESERIALIZE(mAreaY);
		DESERIALIZE(mMin);
		DESERIALIZE(mRounded);
#pragma warning(default:4244; default:4800)
	}

	virtual int gettype()
	{
		return MOD_MINMAX;
	}

	MinmaxModifier()
	{
		mMin = true;
		mV = 1;
		mOnce = 0;
		mAreaX = 2;
		mAreaY = 2;
		mRounded = false;
		mBuf = 0;
		mBufSize = 0;
	}

	virtual ~MinmaxModifier()
	{
		delete[] mBuf;
	}

	virtual int ui()
	{
		int ret = 0;
		ImGui::PushID(mUnique);

		if (!mOnce)
		{
			ImGui::SetNextItemOpen(true, ImGuiCond_Once);
			mOnce = 1;
		}

		if (ImGui::CollapsingHeader("Min/max Modifier"))
		{
			ret = common();

			complexsliderfloat("Strength", &mV, 0, 1, 1, 0.001f);
			complexsliderint("Kernel width", &mAreaX, 1, 20, 2, 1);
			complexsliderint("Kernel height", &mAreaY, 1, 20, 2, 1);

			if (ImGui::Checkbox(mMin ? "Min###minmax" : "Max###minmax", &mMin)) { gDirty = 1; } ImGui::SameLine();
			if (ImGui::Checkbox(mRounded ? "Rounded###rounded" : "Rectangle###rounded", &mRounded)) { gDirty = 1; }
		}
		ImGui::PopID();
		return ret;
	}

	int areahit(int i, int j, int x, int y)
	{
		if (mRounded)
		{
			int x2 = x - mAreaX / 2;
			int y2 = y - mAreaY / 2;
			if (sqrt((float)x2 * x2 + y2 * y2) > (mAreaX + mAreaY) / 4) return 0;
			if ((j + x - mAreaX / 2) > 0 &&
				(j + x - mAreaX / 2) < gDevice->mXRes &&
				(i + y - mAreaY / 2) > 0 &&
				(i + y - mAreaY / 2) < gDevice->mYRes)
				return 1;
		}
		else
		{
			if ((j + x - mAreaX / 2) > 0 &&
				(j + x - mAreaX / 2) < gDevice->mXRes &&
				(i + y - mAreaY / 2) > 0 &&
				(i + y - mAreaY / 2) < gDevice->mYRes)
				return 1;
		}
		return 0;
	}

	virtual void process()
	{
		int i, j;
		// Reuse pre-allocated buffer; grow only when resolution changes (2.1)
		int need = gDevice->mYRes * gDevice->mXRes * 3;
		if (!mBuf || mBufSize != need)
		{
			delete[] mBuf;
			mBuf = new float[need];
			mBufSize = need;
		}
		float * buf = mBuf;
		memcpy(buf, gBitmapProcFloat, gDevice->mYRes * gDevice->mXRes * 3 * sizeof(float));

		// Precompute the kernel mask (the sqrt test only depends on the kernel
		// coordinates, not on the pixel). Areas beyond the fixed table use the
		// original per-tap helper.
		bool mask[64][64];
		bool haveMask = (mAreaX > 0 && mAreaY > 0 && mAreaX <= 64 && mAreaY <= 64);
		if (haveMask)
		{
			int halfX = mAreaX / 2;
			int halfY = mAreaY / 2;
			int lim = (mAreaX + mAreaY) / 4;
			for (int x = 0; x < mAreaX; x++)
			{
				for (int y = 0; y < mAreaY; y++)
				{
					bool ok = true;
					if (mRounded)
					{
						int x2 = x - halfX;
						int y2 = y - halfY;
						if (sqrt((float)x2 * x2 + y2 * y2) > lim) ok = false;
					}
					mask[x][y] = ok;
				}
			}
		}

		int W = gDevice->mXRes;
		int H = gDevice->mYRes;
		int halfX = mAreaX / 2;
		int halfY = mAreaY / 2;
		float strength = mV;
		bool enB = mB_en, enG = mG_en, enR = mR_en;

		if (mMin)
		{
			for (i = 0; i < H; i++)
			{
				for (j = 0; j < W; j++)
				{
					float rmin = 1;
					float gmin = 1;
					float bmin = 1;
					float * dst = gBitmapProcFloat + (i * W + j) * 3;
					int colBase = j - halfX;
					int rowBase = i - halfY;
					int xlo = halfX + 1 - j; if (xlo < 0) xlo = 0;
					int xhi = W - 1 - j + halfX; if (xhi > mAreaX - 1) xhi = mAreaX - 1;
					int ylo = halfY + 1 - i; if (ylo < 0) ylo = 0;
					int yhi = H - 1 - i + halfY; if (yhi > mAreaY - 1) yhi = mAreaY - 1;
					for (int x = 0; x < mAreaX; x++)
					{
						if (haveMask && x >= xlo && x <= xhi)
						{
							for (int y = ylo; y <= yhi; y++)
							{
								if (!mask[x][y]) continue;
								const float * src = buf + ((rowBase + y) * W + (colBase + x)) * 3;
								float b = src[0];
								float g = src[1];
								float r = src[2];
								if (b < bmin) bmin = b;
								if (g < gmin) gmin = g;
								if (r < rmin) rmin = r;
							}
						}
						else if (!haveMask)
						{
							for (int y = 0; y < mAreaY; y++)
							{
								if (areahit(i, j, x, y))
								{
									int ofs = ((i + y - halfY) * W + j + x - halfX) * 3;
									float b = buf[ofs + 0];
									float g = buf[ofs + 1];
									float r = buf[ofs + 2];
									if (b < bmin) bmin = b;
									if (g < gmin) gmin = g;
									if (r < rmin) rmin = r;
								}
							}
						}
						if (enB) dst[0] += (bmin - dst[0]) * strength;
						if (enG) dst[1] += (gmin - dst[1]) * strength;
						if (enR) dst[2] += (rmin - dst[2]) * strength;
					}
				}
			}
		}
		else
		{
			for (i = 0; i < H; i++)
			{
				for (j = 0; j < W; j++)
				{
					float rmax = 0;
					float gmax = 0;
					float bmax = 0;
					float * dst = gBitmapProcFloat + (i * W + j) * 3;
					int colBase = j - halfX;
					int rowBase = i - halfY;
					int xlo = halfX + 1 - j; if (xlo < 0) xlo = 0;
					int xhi = W - 1 - j + halfX; if (xhi > mAreaX - 1) xhi = mAreaX - 1;
					int ylo = halfY + 1 - i; if (ylo < 0) ylo = 0;
					int yhi = H - 1 - i + halfY; if (yhi > mAreaY - 1) yhi = mAreaY - 1;
					for (int x = 0; x < mAreaX; x++)
					{
						if (haveMask && x >= xlo && x <= xhi)
						{
							for (int y = ylo; y <= yhi; y++)
							{
								if (!mask[x][y]) continue;
								const float * src = buf + ((rowBase + y) * W + (colBase + x)) * 3;
								float b = src[0];
								float g = src[1];
								float r = src[2];
								if (b > bmax) bmax = b;
								if (g > gmax) gmax = g;
								if (r > rmax) rmax = r;
							}
						}
						else if (!haveMask)
						{
							for (int y = 0; y < mAreaY; y++)
							{
								if (areahit(i, j, x, y))
								{
									int ofs = ((i + y - halfY) * W + j + x - halfX) * 3;
									float b = buf[ofs + 0];
									float g = buf[ofs + 1];
									float r = buf[ofs + 2];
									if (b > bmax) bmax = b;
									if (g > gmax) gmax = g;
									if (r > rmax) rmax = r;
								}
							}
						}
						if (enB) dst[0] += (bmax - dst[0]) * strength;
						if (enG) dst[1] += (gmax - dst[1]) * strength;
						if (enR) dst[2] += (rmax - dst[2]) * strength;
					}
				}
			}
		}

		// (buffer is reused member storage now — freed in destructor)
	}
};
