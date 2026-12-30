// keyframemanager.h — video keyframes: snapshots, sidecar, interpolation.
// Textually included into main.cpp; uses video globals, gDirty flags,
// the modifier stack, serialize/deserialize_snapshot_*() from main.cpp.
//
// Invariant: gKeyframes[0..gKeyframeCount-1] is always sorted by frame and
// contains at most one key per frame. All lookups use binary search.
#pragma once

// Video keyframes: per-frame full snapshots (Device + Stack)
struct VideoKeyframe {
	int frame;
	JSON_Value *snapshot;  // owns a JSON value with Device + Stack
};

#define KEYFRAME_MAX 4096
VideoKeyframe gKeyframes[KEYFRAME_MAX];
int gKeyframeCount = 0;
bool gKeyframesLoaded = false;  // sidecar loaded for current video
bool gKeyframeSuspendCapture = false;  // suppress auto-capture during apply/load
int gLastAppliedKeyframeIdx = -1;  // index of last applied key (for change detection)
JSON_Value *gKeyframeClipboard = NULL;  // clipboard for copy/paste key params
bool gOptInterpolateKeys = false;  // interpolate modifier parameters between keyframes
static int gLastInterpFrame = -1;  // frame cached by interpolated apply

// --- Video keyframes ---

// Build sidecar path: <video_filename>.keyframes.json
static void keyframe_sidecar_path(char *out, int outSize)
{
	const char *base = strrchr(gVideoFilename, '\\');
	if (!base) base = strrchr(gVideoFilename, '/');
	if (base) base++; else base = gVideoFilename;
	_snprintf(out, outSize, "%s" PATH_SEP "%s.keyframes.json", gStartupCwd, base);
}

// Drop cached apply state after any mutation of the keyframe table.
static void keyframe_invalidate_caches()
{
	gLastAppliedKeyframeIdx = -1;
	gLastInterpFrame = -1;
}

// First index with frame >= target (or count if none).
static int keyframe_lower_bound(int frame)
{
	int lo = 0, hi = gKeyframeCount;
	while (lo < hi)
	{
		int mid = lo + (hi - lo) / 2;
		if (gKeyframes[mid].frame < frame)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo;
}

// Exact key index or -1.
static int keyframe_find_exact(int frame)
{
	int idx = keyframe_lower_bound(frame);
	if (idx < gKeyframeCount && gKeyframes[idx].frame == frame)
		return idx;
	return -1;
}

// Find effective keyframe index for a given frame (max frame <= target).
// Returns -1 if no key applies (use base state).
static int keyframe_find_effective(int frame)
{
	int lo = 0, hi = gKeyframeCount;
	while (lo < hi)
	{
		int mid = lo + (hi - lo) / 2;
		if (gKeyframes[mid].frame <= frame)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo - 1;
}

// Find the first keyframe with frame > targetFrame, returns -1 if none.
static int keyframe_find_next(int targetFrame)
{
	int idx = keyframe_lower_bound(targetFrame + 1);
	return (idx < gKeyframeCount) ? idx : -1;
}

// Restore the sorted, unique invariant after appending/loading entries.
// Duplicate frames keep the later entry (as if the key was re-recorded).
static void keyframe_sort_and_dedupe()
{
	for (int i = 1; i < gKeyframeCount; i++)
	{
		VideoKeyframe cur = gKeyframes[i];
		int j = i - 1;
		while (j >= 0 && gKeyframes[j].frame > cur.frame)
		{
			gKeyframes[j + 1] = gKeyframes[j];
			j--;
		}
		gKeyframes[j + 1] = cur;
	}
	if (gKeyframeCount > 1)
	{
		int out = 0;
		for (int i = 0; i < gKeyframeCount; i++)
		{
			if (out > 0 && gKeyframes[out - 1].frame == gKeyframes[i].frame)
			{
				if (gKeyframes[out - 1].snapshot)
					json_value_free(gKeyframes[out - 1].snapshot);
				gKeyframes[out - 1] = gKeyframes[i];
			}
			else
			{
				if (out != i)
					gKeyframes[out] = gKeyframes[i];
				out++;
			}
		}
		gKeyframeCount = out;
	}
	keyframe_invalidate_caches();
}

// Copy all fields of a keyframe file entry (except "frame") into a new
// snapshot object.
static JSON_Value* keyframe_snapshot_from_entry(JSON_Object *entry)
{
	JSON_Value *snap = json_value_init_object();
	JSON_Object *snapRoot = json_value_get_object(snap);
	size_t fieldCount = json_object_get_count(entry);
	for (size_t j = 0; j < fieldCount; j++)
	{
		const char *key = json_object_get_name(entry, j);
		JSON_Value *val = json_object_get_value(entry, key);
		if (strcmp(key, "frame") == 0) continue;
		json_object_set_value(snapRoot, key, json_value_deep_copy(val));
	}
	return snap;
}

// Append all keys from an already parsed root object ("Keys" array).
static void keyframe_append_from_root(JSON_Object *root)
{
	JSON_Array *keysArr = json_object_get_array(root, "Keys");
	if (!keysArr) return;
	int count = (int)json_array_get_count(keysArr);
	for (int i = 0; i < count && gKeyframeCount < KEYFRAME_MAX; i++)
	{
		JSON_Object *entry = json_array_get_object(keysArr, i);
		if (!entry) continue;
		int frame = (int)json_object_dotget_number(entry, "frame");
		gKeyframes[gKeyframeCount].frame = frame;
		gKeyframes[gKeyframeCount].snapshot = keyframe_snapshot_from_entry(entry);
		gKeyframeCount++;
	}
}

// Load keys for --keys/export (no sidecar video validation). Appends to the
// current table, restores sorted order, and returns the total key count.
static int keyframe_load_keys_file(const char *path)
{
	if (!path || !path[0]) return gKeyframeCount;
	JSON_Value *root_value = json_parse_file(path);
	if (!root_value) return gKeyframeCount;
	JSON_Object *root = json_value_get_object(root_value);
	if (root)
		keyframe_append_from_root(root);
	json_value_free(root_value);
	keyframe_sort_and_dedupe();
	return gKeyframeCount;
}

// Recursively interpolate numeric values between two JSON objects
// Non-numeric, non-object values are kept from dst (earlier keyframe)
static void json_interpolate(JSON_Object *dst, const JSON_Object *src, double t)
{
	size_t count = json_object_get_count(dst);
	for (size_t i = 0; i < count; i++)
	{
		const char *key = json_object_get_name(dst, i);
		JSON_Value *v1 = json_object_get_value(dst, key);
		const JSON_Value *v2 = json_object_get_value(src, key);
		if (!v2) continue;

		if (json_value_get_type(v1) == JSONObject && json_value_get_type(v2) == JSONObject)
		{
			json_interpolate(json_object_get_object(dst, key),
				json_object_get_object(src, key), t);
		}
		else if (json_value_get_type(v1) == JSONNumber && json_value_get_type(v2) == JSONNumber)
		{
			double a = json_value_get_number(v1);
			double b = json_value_get_number(v2);
			json_object_set_number(dst, key, a + t * (b - a));
		}
	}
}

// Build an interpolated snapshot between two surrounding keyframes.
// Returns NULL if interpolation is not possible (fallback to step).
static JSON_Value* keyframe_build_interpolated(int frame)
{
	int prevIdx = keyframe_find_effective(frame);
	if (prevIdx < 0) return NULL;

	int nextIdx = keyframe_find_next(frame);
	if (nextIdx < 0) return NULL;

	// Exactly on a keyframe — no interpolation needed
	if (gKeyframes[prevIdx].frame == frame) return NULL;

	double t = (double)(frame - gKeyframes[prevIdx].frame) /
		(double)(gKeyframes[nextIdx].frame - gKeyframes[prevIdx].frame);
	if (gOptKeyEase == 1)
		t = t * t * (3.0 - 2.0 * t);  // smoothstep ease-in-out

	JSON_Object *rootA = json_value_get_object(gKeyframes[prevIdx].snapshot);
	JSON_Object *rootB = json_value_get_object(gKeyframes[nextIdx].snapshot);
	if (!rootA || !rootB) return NULL;

	// Different devices — cannot interpolate, fall back to step
	int devA = (int)json_object_dotget_number(rootA, "Config.gDeviceId");
	int devB = (int)json_object_dotget_number(rootB, "Config.gDeviceId");
	if (devA != devB) return NULL;

	// Full stack compatibility check: a partial interpolation would silently
	// mix parameters of two different modifier pipelines, so fall back to
	// step when item counts or modifier types differ.
	int itemsA = 0, itemsB = 0;
	char path[256];
	while (itemsA < 32)
	{
		sprintf(path, "Stack.Item[%d]", itemsA);
		if (!json_object_dotget_object(rootA, path)) break;
		itemsA++;
	}
	while (itemsB < 32)
	{
		sprintf(path, "Stack.Item[%d]", itemsB);
		if (!json_object_dotget_object(rootB, path)) break;
		itemsB++;
	}
	if (itemsA != itemsB) return NULL;
	for (int n = 0; n < itemsA; n++)
	{
		sprintf(path, "Stack.Item[%d]", n);
		JSON_Object *itemA = json_object_dotget_object(rootA, path);
		JSON_Object *itemB = json_object_dotget_object(rootB, path);
		int typeA = (int)json_object_get_number(itemA, "Type");
		int typeB = (int)json_object_get_number(itemB, "Type");
		if (typeA != typeB) return NULL;
	}

	// Deep copy earlier keyframe as base
	JSON_Value *result = json_value_deep_copy(gKeyframes[prevIdx].snapshot);
	JSON_Object *root = json_value_get_object(result);

	// Interpolate modifier stack parameters
	for (int n = 0; n < itemsA; n++)
	{
		sprintf(path, "Stack.Item[%d]", n);
		JSON_Object *itemA = json_object_dotget_object(rootA, path);
		JSON_Object *itemB = json_object_dotget_object(rootB, path);
		JSON_Object *itemDst = json_object_dotget_object(root, path);
		if (!itemDst) continue;

		size_t fieldCount = json_object_get_count(itemA);
		for (size_t i = 0; i < fieldCount; i++)
		{
			const char *key = json_object_get_name(itemA, i);
			JSON_Value *v1 = json_object_get_value(itemA, key);
			const JSON_Value *v2 = json_object_get_value(itemB, key);
			if (!v1 || !v2) continue;

			// Skip: Name, Type, mEnabled, *_en booleans
			if (strcmp(key, "Name") == 0 || strcmp(key, "Type") == 0 ||
				strcmp(key, "mEnabled") == 0 || strstr(key, "_en") != NULL)
				continue;

			if (json_value_get_type(v1) == JSONNumber && json_value_get_type(v2) == JSONNumber)
			{
				double a = json_value_get_number(v1);
				double b = json_value_get_number(v2);
				json_object_set_number(itemDst, key, a + t * (b - a));
			}
		}
	}

	return result;
}

// Apply effective keyframe's snapshot to live state (Device + Stack)
static void keyframe_apply(int frame)
{
	if (gOptInterpolateKeys)
	{
		if (frame == gLastInterpFrame) return;
		gLastInterpFrame = frame;
		gLastAppliedKeyframeIdx = -1;  // invalidate step cache

		JSON_Value *interp = keyframe_build_interpolated(frame);
		if (interp)
		{
			gKeyframeSuspendCapture = true;
			JSON_Object *root = json_value_get_object(interp);
			deserialize_snapshot_from_json(root);
			gDirty = 1;
			gDirtyPic = 1;
			gKeyframeSuspendCapture = false;
			json_value_free(interp);
			return;
		}
		// Interpolation not possible — fall through to step behavior
	}

	gLastInterpFrame = -1;  // invalidate interp cache

	int idx = keyframe_find_effective(frame);
	if (idx == gLastAppliedKeyframeIdx) return;  // no change
	gLastAppliedKeyframeIdx = idx;

	gKeyframeSuspendCapture = true;

	if (idx >= 0 && gKeyframes[idx].snapshot)
	{
		JSON_Object *root = json_value_get_object(gKeyframes[idx].snapshot);
		deserialize_snapshot_from_json(root);
	}

	gDirty = 1;
	gDirtyPic = 1;
	gKeyframeSuspendCapture = false;
}

// Mark sidecar for debounced write: the actual disk write happens in the
// main loop ~500ms after the last change, not on every slider drag (2.3)
static void keyframe_mark_sidecar_dirty()
{
	gKeyframesSidecarDirty = true;
	gKeyframesSidecarLastChange = SDL_GetTicks();
}

// --- Keyframe undo/redo (P1): snapshots of the keyframe table ---
struct KeyframeHistState {
	std::vector<int> frames;
	std::vector<JSON_Value*> snaps;
};
static std::vector<KeyframeHistState> gKfUndoStack;
static std::vector<KeyframeHistState> gKfRedoStack;

static KeyframeHistState keyframe_capture_state()
{
	KeyframeHistState h;
	h.frames.reserve((size_t)gKeyframeCount);
	h.snaps.reserve((size_t)gKeyframeCount);
	for (int i = 0; i < gKeyframeCount; i++)
	{
		h.frames.push_back(gKeyframes[i].frame);
		h.snaps.push_back(gKeyframes[i].snapshot ? json_value_deep_copy(gKeyframes[i].snapshot) : NULL);
	}
	return h;
}

static void keyframe_free_state(KeyframeHistState& h)
{
	for (size_t i = 0; i < h.snaps.size(); i++)
		if (h.snaps[i]) json_value_free(h.snaps[i]);
	h.snaps.clear();
	h.frames.clear();
}

static void keyframe_clear_history()
{
	for (size_t i = 0; i < gKfUndoStack.size(); i++) keyframe_free_state(gKfUndoStack[i]);
	for (size_t i = 0; i < gKfRedoStack.size(); i++) keyframe_free_state(gKfRedoStack[i]);
	gKfUndoStack.clear();
	gKfRedoStack.clear();
}

static void keyframe_push_undo()
{
	gKfUndoStack.push_back(keyframe_capture_state());
	if (gKfUndoStack.size() > 32)
	{
		keyframe_free_state(gKfUndoStack.front());
		gKfUndoStack.erase(gKfUndoStack.begin());
	}
	for (size_t i = 0; i < gKfRedoStack.size(); i++) keyframe_free_state(gKfRedoStack[i]);
	gKfRedoStack.clear();
}

static void keyframe_restore_state(const KeyframeHistState& h)
{
	for (int i = 0; i < gKeyframeCount; i++)
	{
		if (gKeyframes[i].snapshot) json_value_free(gKeyframes[i].snapshot);
		gKeyframes[i].snapshot = 0;
	}
	gKeyframeCount = 0;
	for (size_t i = 0; i < h.frames.size() && gKeyframeCount < KEYFRAME_MAX; i++)
	{
		gKeyframes[gKeyframeCount].frame = h.frames[i];
		gKeyframes[gKeyframeCount].snapshot = h.snaps[i] ? json_value_deep_copy(h.snaps[i]) : NULL;
		gKeyframeCount++;
	}
	gKeyframesLoaded = true;
	keyframe_invalidate_caches();
	keyframe_mark_sidecar_dirty();
	gKeyframeSuspendCapture = true;
	keyframe_apply(gVideoCurrentFrame);
}

static bool keyframe_can_undo() { return !gKfUndoStack.empty(); }
static bool keyframe_can_redo() { return !gKfRedoStack.empty(); }

static void keyframe_undo()
{
	if (gKfUndoStack.empty()) return;
	KeyframeHistState prev = gKfUndoStack.back();
	gKfUndoStack.pop_back();
	gKfRedoStack.push_back(keyframe_capture_state());
	keyframe_restore_state(prev);
	keyframe_free_state(prev);
}

static void keyframe_redo()
{
	if (gKfRedoStack.empty()) return;
	KeyframeHistState next = gKfRedoStack.back();
	gKfRedoStack.pop_back();
	gKfUndoStack.push_back(keyframe_capture_state());
	keyframe_restore_state(next);
	keyframe_free_state(next);
}

// Insert/replace a snapshot at exact frame, keeping the table sorted.
static void keyframe_set_snapshot(int frame, JSON_Value *snapshot)
{
	keyframe_push_undo();
	int idx = keyframe_find_exact(frame);
	if (idx >= 0)
	{
		if (gKeyframes[idx].snapshot)
			json_value_free(gKeyframes[idx].snapshot);
		gKeyframes[idx].snapshot = snapshot;
	}
	else
	{
		if (gKeyframeCount >= KEYFRAME_MAX)
		{
			if (snapshot) json_value_free(snapshot);
			return;
		}
		int pos = keyframe_lower_bound(frame);
		for (int i = gKeyframeCount; i > pos; i--)
			gKeyframes[i] = gKeyframes[i - 1];
		gKeyframes[pos].frame = frame;
		gKeyframes[pos].snapshot = snapshot;
		gKeyframeCount++;
	}
	keyframe_invalidate_caches();
	keyframe_mark_sidecar_dirty();
}

// Create or update a keyframe at exact frame from current live state
static void keyframe_upsert(int frame)
{
	// On first keyframe creation, mark sidecar as loaded (enables saving)
	if (!gKeyframesLoaded)
		gKeyframesLoaded = true;

	build_applystack();
	JSON_Value *snap = json_value_init_object();
	serialize_snapshot_to_json(json_value_get_object(snap));
	keyframe_set_snapshot(frame, snap);
}

// Delete keyframe at exact frame
static void keyframe_delete(int frame)
{
	int idx = keyframe_find_exact(frame);
	if (idx < 0) return;
	keyframe_push_undo();
	if (gKeyframes[idx].snapshot)
		json_value_free(gKeyframes[idx].snapshot);
	for (int j = idx; j < gKeyframeCount - 1; j++)
		gKeyframes[j] = gKeyframes[j + 1];
	gKeyframeCount--;
	keyframe_invalidate_caches();
	keyframe_mark_sidecar_dirty();
}

// Save all keyframes to sidecar JSON
static void keyframe_save_sidecar()
{
	if (!gVideoMode || !gKeyframesLoaded) return;

	char path[MAX_PATH];
	keyframe_sidecar_path(path, sizeof(path));

	JSON_Value *root_value = json_value_init_object();
	JSON_Object *root = json_value_get_object(root_value);

	json_object_dotset_string(root, "Video.File", gVideoFilename);
	json_object_dotset_number(root, "Video.FpsNum", gVideoFpsNum);
	json_object_dotset_number(root, "Video.FpsDen", gVideoFpsDen);
	json_object_dotset_number(root, "Video.TotalFrames", gVideoTotalFrames);

	json_object_set_value(root, "Keys", json_value_init_array());
	JSON_Array *keysArr = json_object_get_array(root, "Keys");

	for (int i = 0; i < gKeyframeCount; i++)
	{
		JSON_Value *entryVal = json_value_init_object();
		json_array_append_value(keysArr, entryVal);
		JSON_Object *entry = json_value_get_object(entryVal);
		json_object_dotset_number(entry, "frame", gKeyframes[i].frame);

		if (gKeyframes[i].snapshot)
		{
			JSON_Object *snap = json_value_get_object(gKeyframes[i].snapshot);
			// Copy all fields from snapshot into entry (Device.*, Stack.*)
			size_t fieldCount = json_object_get_count(snap);
			for (size_t j = 0; j < fieldCount; j++)
			{
				const char *key = json_object_get_name(snap, j);
				JSON_Value *val = json_object_get_value(snap, key);
				json_object_set_value(entry, key, json_value_deep_copy(val));
			}
		}
	}

	json_serialize_to_file_pretty(root_value, path);
	json_value_free(root_value);

	// Verify write succeeded
	FILE *ftest = fopen(path, "r");
	if (ftest)
		fclose(ftest);
	else
		fprintf(stderr, "DIAG: keyframe_save_sidecar() FAILED to write '%s'\n", path);
}

// Write pending sidecar changes immediately (debounce flush, 2.3)
static void keyframe_flush_sidecar()
{
	if (gKeyframesSidecarDirty)
	{
		keyframe_save_sidecar();
		gKeyframesSidecarDirty = false;
	}
}

// Load keyframes from sidecar JSON
static void keyframe_load_sidecar()
{
	gKeyframeCount = 0;
	gKeyframesLoaded = false;
	keyframe_invalidate_caches();

	char path[MAX_PATH];
	keyframe_sidecar_path(path, sizeof(path));

	JSON_Value *root_value = json_parse_file(path);
	if (!root_value) return;  // no sidecar — fine

	JSON_Object *root = json_value_get_object(root_value);

	// Validate video matches
	const char *file = json_object_dotget_string(root, "Video.File");
	if (!file || _stricmp(file, gVideoFilename) != 0)
	{
		fprintf(stderr, "DIAG: keyframe_load_sidecar() video mismatch, ignoring\n");
		json_value_free(root_value);
		return;
	}

	gKeyframesLoaded = true;
	if (root)
		keyframe_append_from_root(root);
	keyframe_sort_and_dedupe();

	fprintf(stderr, "DIAG: keyframe_load_sidecar() loaded %d keyframes from '%s'\n", gKeyframeCount, path);
	json_value_free(root_value);
}

// Clear all keyframes and free snapshots
static void keyframe_clear()
{
	for (int i = 0; i < gKeyframeCount; i++)
	{
		if (gKeyframes[i].snapshot)
			json_value_free(gKeyframes[i].snapshot);
		gKeyframes[i].snapshot = 0;
	}
	gKeyframeCount = 0;
	gKeyframesLoaded = false;
	keyframe_invalidate_caches();
	keyframe_clear_history();
	if (gKeyframeClipboard) { json_value_free(gKeyframeClipboard); gKeyframeClipboard = NULL; }
}

// --- End video keyframes ---
