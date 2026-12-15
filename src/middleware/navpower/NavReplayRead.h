// Replay playback side: the spec structs read back through a RecordReader.
//
// A RecordReader has the same vtable layout as RecordWriter, but every field call fills
// the value in place from the replay stream. The Read* functions mirror the Write*
// serializers in NavReplaySpecs field for field.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavReplaySpecs.h"

namespace navpower::replay {

class RecordReader {
public:
    virtual ~RecordReader() = default;
    virtual void ReadMarker2(const char* name) = 0;
    virtual void ReadMarker3(const char* name) = 0;
    virtual void ReadMarker4(const char* name) = 0;
    virtual void ReadInt(const char* name, int32_t* value) = 0;
    virtual void ReadU8(const char* name, uint8_t* value, uint32_t hex) = 0;
    virtual void ReadU16(const char* name, uint16_t* value, uint32_t hex) = 0;
    virtual void ReadU32(const char* name, uint32_t* value, uint32_t hex) = 0;
    virtual void ReadU64(const char* name, uint64_t* value, uint32_t hex) = 0;
    virtual void ReadBool(const char* name, bool* value) = 0;
    virtual void ReadFloat(const char* name, float* value) = 0;
    virtual void ReadVec3(const char* name, Vec3* value) = 0;
    virtual void ReadRotation(const char* name, Rotation* value) = 0;
    virtual void ReadSlot14(const char* name, Slot14Value* value) = 0;
    virtual void ReadColor(const char* name, Color* value) = 0;
    virtual void ReadString(const char* name, char* value, const char* extra) = 0;
    virtual void ReadBlob(void* data, uint32_t size) = 0;
    virtual void BeginStruct(const char* name) = 0;
    virtual void EndStruct() = 0;
};

// Header of one logged record as the playback stream presents it.
struct RecordHeader {
    uint32_t category = 0;  // replay::Category
    uint16_t type = 0;      // command id within the category
    uint32_t data = 0;      // NOTE: passed to the decoder unchanged; meaning per stream
    float time = 0;
};

// Replay stream being played back: a RecordReader that can also step over record headers
// and rewind to the last saved position.
class ReplaySource : public RecordReader {
public:
    virtual void SavePosition() = 0;     // vtable +0x50
    virtual void RestorePosition() = 0;  // vtable +0x54
    virtual bool ReadHeader(uint32_t* category, uint16_t* type, uint32_t* data, float* time) = 0;  // +0x58
    virtual void BeginRecord() = 0;      // vtable +0x5C
};

void ReadTriangle(RecordReader& r, Triangle& tri);
void ReadObstacleData(RecordReader& r, ObstacleData& data);
void ReadPathSpec(RecordReader& r, PathSpec& spec);
void ReadLinkData(RecordReader& r, LinkData& data);
void ReadAsyncSimSpec(RecordReader& r, AsyncSimSpec& spec);
void ReadRadiusData(RecordReader& r, RadiusData& data);
void ReadPathCreationOptions(RecordReader& r, PathCreationOptions& options);
bool ReadGotoPosSpec(RecordReader& r, GotoPosSpec& spec);  // always true
void ReadMoverTune(RecordReader& r, MoverTune& tune);
void ReadNavigatorTune(RecordReader& r, NavigatorTune& tune);

}  // namespace navpower::replay
