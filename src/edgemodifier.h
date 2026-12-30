class EdgeModifier : public Modifier
{
public:
	float mThreshold;
	float mV;
	bool mDirectional;
	bool mSeparate;
	bool mAntialias;
	float mFillColor[3];
	float mDirection;
	int mOnce;
	float *mXEdge;  // pre-allocated working buffers (2.1)
	float *mYEdge;
	int mEdgeSize;

	virtual char *getname() { return "Edge"; }


	virtual void serialize(JSON_Object *root)
	{
		SERIALIZE(mV);
		SERIALIZE(mThreshold);
		SERIALIZE(mDirectional);
		SERIALIZE(mSeparate);
		SERIALIZE(mAntialias);
		SERIALIZE(mDirection);
		SERIALIZE(mFillColor[0]);
		SERIALIZE(mFillColor[1]);
		SERIALIZE(mFillColor[2]);
	}

	virtual void deserialize(JSON_Object * root)
	{
#pragma warning(disable:4244; disable:4800)
		DESERIALIZE(mV);
		DESERIALIZE(mThreshold);
		DESERIALIZE(mDirectional);
		DESERIALIZE(mSeparate);
		DESERIALIZE(mAntialias);
		DESERIALIZE(mDirection);
		DESERIALIZE(mFillColor[0]);
		DESERIALIZE(mFillColor[1]);
		DESERIALIZE(mFillColor[2]);
#pragma warning(default:4244; default:4800)
	}

	virtual int gettype()
	{
		return MOD_EDGE;
	}


	EdgeModifier()
	{
		mV = 1;
		mThreshold = 1;
		mOnce = 0;
		mSeparate = false;
		mDirectional = false;
		mAntialias = false;
		mFillColor[0] = 0;
		mFillColor[1] = 0;
		mFillColor[2] = 0;
		mDirection = 0;
		mXEdge = 0;
		mYEdge = 0;
		mEdgeSize = 0;
	}

	virtual ~EdgeModifier()
	{
		delete[] mXEdge;
		delete[] mYEdge;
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

		if (ImGui::CollapsingHeader("Edge Modifier"))
		{
			ret = common();

			complexsliderfloat("Strength", &mV, 0, 1, 1, 0.001f);
			complexsliderfloat("Threshold", &mThreshold, 0, 2, 1, 0.001f);
			complexsliderfloat("Direction", &mDirection, 0, 1, 0, 0.001f);

			if (ImGui::ColorEdit3("##fill", mFillColor)) { gDirty = 1; } ImGui::SameLine();
			if (ImGui::Button("Reset##fill   ")) { gDirty = 1; mFillColor[0] = 0; mFillColor[1] = 0; mFillColor[2] = 0; } ImGui::SameLine();
			ImGui::Text("Fill color");

			if (ImGui::Checkbox("Separate color", &mSeparate)) { gDirty = 1; }ImGui::SameLine();
			if (ImGui::Checkbox("Directional", &mDirectional)) { gDirty = 1; } ImGui::SameLine();
			if (ImGui::Checkbox("Antialiased", &mAntialias)) { gDirty = 1; }
		}
		ImGui::PopID();
		return ret;
	}

	virtual void process()
	{
		float matrix_x[] =
		{
			-1, 0, 1,
			-2, 0, 2,
			-1, 0, 1
		};

		float matrix_y[] =
		{
			-1, -2, -1,
			 0,  0,  0,
			 1,  2,  1
		};

		// Reuse pre-allocated buffers; grow only when resolution changes (2.1)
		int need = 3 * gDevice->mXRes * gDevice->mYRes;
		if (!mXEdge || !mYEdge || mEdgeSize != need)
		{
			delete[] mXEdge;
			delete[] mYEdge;
			mXEdge = new float[need];
			mYEdge = new float[need];
			mEdgeSize = need;
		}
		float *xedge = mXEdge;
		float *yedge = mYEdge;

		int i, j;
		int W = gDevice->mXRes;
		int H = gDevice->mYRes;
		const float *in = gBitmapProcFloat;
		for (i = 0; i < H; i++)
		{
			for (j = 0; j < W; j++)
			{
				int c;
				if (i > 1 && i < H - 1 && j > 1 && j < W - 1)
				{
					// Interior fast path: all 9 taps inside the image. Only the
					// non-zero Sobel taps are accumulated, in the original order.
					const float *p00 = in + ((i - 1) * W + (j - 1)) * 3;
					const float *p10 = p00 + 3;
					const float *p20 = p00 + 6;
					const float *p01 = p00 + W * 3;
					const float *p21 = p01 + 6;
					const float *p02 = p01 + W * 3;
					const float *p12 = p02 + 3;
					const float *p22 = p02 + 6;
					float *xo = xedge + (i * W + j) * 3;
					float *yo = yedge + (i * W + j) * 3;
					for (c = 0; c < 3; c++)
					{
						float ccx = 0;
						ccx += -1 * p00[c];
						ccx += 1 * p20[c];
						ccx += -2 * p01[c];
						ccx += 2 * p21[c];
						ccx += -1 * p02[c];
						ccx += 1 * p22[c];
						float ccy = 0;
						ccy += -1 * p00[c];
						ccy += -2 * p10[c];
						ccy += -1 * p20[c];
						ccy += 1 * p02[c];
						ccy += 2 * p12[c];
						ccy += 1 * p22[c];
						xo[c] = ccx;
						yo[c] = ccy;
					}
				}
				else
				{
					for (c = 0; c < 3; c++)
					{
						float ccx = 0;
						float ccy = 0;
						int x, y, m;
						for (y = -1, m = 0; y < 2; y++)
						{
							for (x = -1; x < 2; x++, m++)
							{
								if (x + j > 0 && x + j < W &&
									y + i > 0 && y + i < H)
								{
									ccx += matrix_x[m] * in[((i + y) * W + j + x) * 3 + c];
									ccy += matrix_y[m] * in[((i + y) * W + j + x) * 3 + c];
								}
							}
						}
						xedge[(i * W + j) * 3 + c] = ccx;
						yedge[(i * W + j) * 3 + c] = ccy;
					}
				}
			}
		}

		if (!mSeparate)
		{
			for (i = 0; i < gDevice->mXRes * gDevice->mYRes; i++)
			{
				float x = (xedge[i * 3 + 0] + xedge[i * 3 + 1] + xedge[i * 3 + 2]) / 3;
				xedge[i * 3 + 0] = x;
				xedge[i * 3 + 1] = x;
				xedge[i * 3 + 2] = x;
				float y = (yedge[i * 3 + 0] + yedge[i * 3 + 1] + yedge[i * 3 + 2]) / 3;
				yedge[i * 3 + 0] = y;
				yedge[i * 3 + 1] = y;
				yedge[i * 3 + 2] = y;
			}

		}

		if (mAntialias)
		{
			if (mDirectional)
			{
				float xdir = (float)sin(mDirection * 2 * M_PI);
				float ydir = (float)cos(mDirection * 2 * M_PI);

				for (i = 0; i < gDevice->mXRes * gDevice->mYRes; i++)
				{
					if (mB_en && (xedge[i * 3 + 0] * xdir + yedge[i * 3 + 0] * ydir) > mThreshold)
					{
						float p = (xedge[i * 3 + 0] * xdir + yedge[i * 3 + 0] * ydir) - mThreshold;
						if (p > 1) p = 1;
						gBitmapProcFloat[i * 3 + 0] += (mFillColor[0] - gBitmapProcFloat[i * 3 + 0]) * mV * p;
					}
					if (mG_en && (xedge[i * 3 + 1] * xdir + yedge[i * 3 + 1] * ydir) > mThreshold)
					{
						float p = (xedge[i * 3 + 1] * xdir + yedge[i * 3 + 1] * ydir) - mThreshold;
						if (p > 1) p = 1;
						gBitmapProcFloat[i * 3 + 1] += (mFillColor[1] - gBitmapProcFloat[i * 3 + 1]) * mV * p;
					}
					if (mR_en && (xedge[i * 3 + 2] * xdir + yedge[i * 3 + 2] * ydir) > mThreshold)
					{
						float p = (xedge[i * 3 + 2] * xdir + yedge[i * 3 + 2] * ydir) - mThreshold;
						if (p > 1) p = 1;
						gBitmapProcFloat[i * 3 + 2] += (mFillColor[2] - gBitmapProcFloat[i * 3 + 2]) * mV * p;
					}
				}
			}
			else
			{
				for (i = 0; i < gDevice->mXRes * gDevice->mYRes; i++)
				{
					if (mB_en && ((abs(xedge[i * 3 + 0]) + abs(yedge[i * 3 + 0])) > mThreshold))
					{
						float p = abs(yedge[i * 3 + 0]) + abs(xedge[i * 3 + 0]) - mThreshold;
						if (p > 1) p = 1;
						gBitmapProcFloat[i * 3 + 0] += (mFillColor[0] - gBitmapProcFloat[i * 3 + 0]) * mV * p;
					}
					if (mG_en && ((abs(xedge[i * 3 + 1]) + abs(yedge[i * 3 + 1])) > mThreshold))
					{
						float p = abs(yedge[i * 3 + 1]) + abs(xedge[i * 3 + 1]) - mThreshold;
						if (p > 1) p = 1;
						gBitmapProcFloat[i * 3 + 1] += (mFillColor[1] - gBitmapProcFloat[i * 3 + 1]) * mV * p;
					}
					if (mR_en && ((abs(xedge[i * 3 + 2]) + abs(yedge[i * 3 + 2])) > mThreshold))
					{
						float p = abs(yedge[i * 3 + 2]) + abs(xedge[i * 3 + 2]) - mThreshold;
						if (p > 1) p = 1;
						gBitmapProcFloat[i * 3 + 2] += (mFillColor[2] - gBitmapProcFloat[i * 3 + 2]) * mV * p;
					}
				}
			}
		}
		else
		{
			if (mDirectional)
			{
				float xdir = (float)sin(mDirection * 2 * M_PI);
				float ydir = (float)cos(mDirection * 2 * M_PI);

				for (i = 0; i < gDevice->mXRes * gDevice->mYRes; i++)
				{
					if (mB_en && (xedge[i * 3 + 0] * xdir + yedge[i * 3 + 0] * ydir) > mThreshold) gBitmapProcFloat[i * 3 + 0] += (mFillColor[0] - gBitmapProcFloat[i * 3 + 0]) * mV;
					if (mG_en && (xedge[i * 3 + 1] * xdir + yedge[i * 3 + 1] * ydir) > mThreshold) gBitmapProcFloat[i * 3 + 1] += (mFillColor[1] - gBitmapProcFloat[i * 3 + 1]) * mV;
					if (mR_en && (xedge[i * 3 + 2] * xdir + yedge[i * 3 + 2] * ydir) > mThreshold) gBitmapProcFloat[i * 3 + 2] += (mFillColor[2] - gBitmapProcFloat[i * 3 + 2]) * mV;
				}
			}
			else
			{
				for (i = 0; i < gDevice->mXRes * gDevice->mYRes; i++)
				{
					if (mB_en && (abs(xedge[i * 3 + 0]) > mThreshold || abs(yedge[i * 3 + 0]) > mThreshold)) gBitmapProcFloat[i * 3 + 0] += (mFillColor[0] - gBitmapProcFloat[i * 3 + 0]) * mV;
					if (mG_en && (abs(xedge[i * 3 + 1]) > mThreshold || abs(yedge[i * 3 + 1]) > mThreshold)) gBitmapProcFloat[i * 3 + 1] += (mFillColor[1] - gBitmapProcFloat[i * 3 + 1]) * mV;
					if (mR_en && (abs(xedge[i * 3 + 2]) > mThreshold || abs(yedge[i * 3 + 2]) > mThreshold)) gBitmapProcFloat[i * 3 + 2] += (mFillColor[2] - gBitmapProcFloat[i * 3 + 2]) * mV;
				}
			}
		}
		// (buffers are reused member storage now — freed in destructor)
	}

};
