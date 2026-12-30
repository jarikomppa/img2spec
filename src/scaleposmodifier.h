class ScalePosModifier : public Modifier
{
public:
	int mX, mY;
	bool mHQ;
	float mScale;
	int mOnce;
	unsigned int *mTemp;  // pre-allocated resample buffer (2.1)
	int mTempSize;

	virtual char *getname() { return "ScalePos"; }


	virtual void serialize(JSON_Object * root)
	{
		SERIALIZE(mX);
		SERIALIZE(mY);
		SERIALIZE(mHQ);
		SERIALIZE(mScale);
	}

	virtual void deserialize(JSON_Object * root)
	{
#pragma warning(disable:4244; disable:4800)
		DESERIALIZE(mX);
		DESERIALIZE(mY);
		DESERIALIZE(mHQ);
		DESERIALIZE(mScale);
#pragma warning(default:4244; default:4800)
	}

	virtual int gettype()
	{
		return MOD_SCALEPOS;
	}

	ScalePosModifier()
	{
		mHQ = false;
		mX = 0;
		mY = 0;
		mScale = 1;
		gDirtyPic = 1;
		mOnce = 0;
		mTemp = 0;
		mTempSize = 0;
	}

	virtual ~ScalePosModifier()
	{
		delete[] mTemp;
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

		if (ImGui::CollapsingHeader("Scale / Position Modifier"))
		{
			ret = common(0); // don't show RGB enable controls

			if (complexsliderfloat("Scale", &mScale, 0, 4, 1, 0.001f)) gDirtyPic = 1;

			if (ImGui::Button("Fit horizontally")) { if (gSourceImageX) mScale = (float)gDevice->mXRes / gSourceImageX; gDirtyPic = 1; gDirty = 1; } ImGui::SameLine();
			if (ImGui::Button("Fit vertically")) { if (gSourceImageX) mScale = (float)gDevice->mYRes / gSourceImageY; gDirtyPic = 1; gDirty = 1; }
		
			if (complexsliderint("X Offset", &mX, -gDevice->mXRes, (int)floor(gSourceImageX * mScale), 0, 1)) gDirtyPic = 1;
			if (complexsliderint("Y Offset", &mY, -gDevice->mYRes, (int)floor(gSourceImageY * mScale), 0, 1)) gDirtyPic = 1;
			if (ImGui::Button("Center horizontally")) { mX = (int)floor(-gSourceImageX * mScale / 2 + gDevice->mXRes / 2); gDirtyPic = 1; gDirty = 1; } ImGui::SameLine();
			if (ImGui::Button("Center vertically")) { mY = (int)floor(-gSourceImageY * mScale / 2 + gDevice->mYRes / 2); gDirtyPic = 1; gDirty = 1; }

			if (ImGui::Checkbox("High quality scaling", &mHQ)) { gDirty = 1; gDirtyPic = 1; }

		}
		ImGui::PopID();
		return ret;
	}

	virtual void process()
	{
		if (gDirtyPic && gSourceImageData)
		{
			// Fast path (P2): source already matches the device resolution and
			// the modifier is a 1:1 copy (common video workflow where the
			// decoder scales to device size). Skip stbir entirely.
			if (mHQ && mScale == 1.0f && mX == 0 && mY == 0 &&
				gSourceImageX == gDevice->mXRes && gSourceImageY == gDevice->mYRes)
			{
				int n = gDevice->mXRes * gDevice->mYRes;
				memcpy(gBitmapOrig, gSourceImageData, (size_t)n * 4);
				for (int k = 0; k < n; k++)
					gBitmapOrig[k] |= 0xff000000;
				update_texture(gTextureOrig, gBitmapOrig);
				bitmap_to_float(gBitmapOrig);
				return;
			}
			int i, j;
			int h = (int)floor(gSourceImageY * mScale);
			int w = (int)floor(gSourceImageX * mScale);
			// Reuse pre-allocated resample buffer; grow only when scaled size grows (2.1)
			unsigned int *temp = 0;
			if (h > 0 && w > 0)
			{
				if (!mTemp || mTempSize < h * w)
				{
					delete[] mTemp;
					mTemp = new unsigned int[h * w];
					mTempSize = h * w;
				}
				temp = mTemp;
			if (mHQ)
			{
				stbir_resize_uint8(
					(unsigned char*)gSourceImageData, gSourceImageX, gSourceImageY, 0,
					(unsigned char*)temp, w, h, 0, 4);
			}
			else
			{
				for (i = 0; i < h; i++)
				{
					for (j = 0; j < w; j++)
					{
						temp[i * w + j] = gSourceImageData[(i * gSourceImageY / h) * gSourceImageX + (j * gSourceImageX / w)] | 0xff000000;
					}
				}
			}
			} // if (h > 0 && w > 0)

			for (i = 0; i < gDevice->mYRes; i++)
			{
				for (j = 0; j < gDevice->mXRes; j++)
				{
					int pix = 0xff000000;
					if (j - mX >= 0 &&
						j - mX < w &&
						i - mY >= 0 &&
						i - mY < h)
					{
						pix = temp[(i - mY) * w + j - mX] | 0xff000000;
					}
					gBitmapOrig[i * gDevice->mXRes + j] = pix;
				}
			}
			// (temp is reused member storage now — freed in destructor)

			update_texture(gTextureOrig, gBitmapOrig);

			bitmap_to_float(gBitmapOrig);
		}
	}

};
