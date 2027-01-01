#pragma once
#include "AnimationEdit.h"

#include <set>
#include <string>
#include <vector>

// A key on the timeline. One key of a bone holds its position, rotation and scale.
struct ClipKey
{
	enum class Kind
	{
		Event,
		Bone,
		Shape
	};

	Kind kind = Kind::Bone;
	std::string track; // The bone or shape. Empty for events.
	float time = 0;
	int event = -1; // Two events can share a time, so they also keep their position in the list.

	bool operator<(const ClipKey& other) const;
};

using ClipKeys = std::set<ClipKey>;

struct ClipTrack
{
	ClipKey::Kind kind = ClipKey::Kind::Bone;
	std::string name;
	std::vector<ClipKey> keys;
	bool edited = false;
};

// Changes the keys, events and length of a clip. The changes go to its edit, on top of the source clip.
class ClipEditor
{
public:
	using Json = Animation::Json;
	// Two keys of a track that are closer than this are the same key.
	static constexpr float KeyGap = .0001f;

	// The source is the clip without edits. A null edit means that nothing has changed.
	ClipEditor(const Animation::Rig& source, Json& edit);

	std::vector<ClipTrack> Tracks() const;
	// The settings of every key on a track.
	Json Keys(ClipKey::Kind kind, const std::string& track) const;
	bool Edited() const { return !edit.is_null(); }

	void KeyPose(const std::string& bone, float time, const Animation::Pose& pose);
	void KeyShape(const std::string& shape, float time, float value);
	ClipKey AddEvent(float time, const std::string& name);
	void RestoreSourceEvents(bool wasUnedited);
	// The settings of a key. Call it only to change them, because it moves the source keys into the edit.
	Json* Find(const ClipKey& key);
	// The settings of a key without changing the clip. Null when the key is gone.
	Json Read(const ClipKey& key) const;

	// The keys that end up under a moved key are replaced. Returns the keys at their new times.
	ClipKeys Move(const ClipKeys& keys, float delta);
	void Remove(const ClipKeys& keys);
	Json Copy(const ClipKeys& keys) const;
	ClipKeys Paste(const Json& copied, float time);

	float Offset() const;
	float Length() const;
	// Cuts the start of the source clip. Every key keeps its pose.
	void SetOffset(float offset);
	void SetLength(float length);
	void Revert();

private:
	const Animation::Clip& Clip() const { return source.clips.front(); }
	Json& Edit();
	Json& Rows(ClipKey::Kind kind, const std::string& track);
	Json SourceRows(ClipKey::Kind kind, const std::string& track) const;
	// The rows of the edit, or null while the track still follows the source.
	const Json* EditedRows(ClipKey::Kind kind, const std::string& track) const;
	std::vector<float> SourceTimes(const Animation::Track& track) const;

	const Animation::Rig& source;
	Json& edit;
};
