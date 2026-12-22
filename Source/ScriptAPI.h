#pragma once
#include <cstdint>

namespace Scripts {
// Kept in lockstep with NativeBridge.Api. All pointers are borrowed for one synchronous call.
struct Frame {
    float delta, elapsed, wheel;
    int tick, gameGizmos, frame, width, height;
    uint8_t keys[512], mouse[6];
};
struct RayQuery {
    float origin[3], direction[3], distance;
    int mask, triggers, target, capacity;
};
struct RayResult {
    const char* owner;
    const char* collider;
    float distance, point[3], normal[3], uv[2];
    int triangle;
};
struct Api {
    const uint8_t* (*command)(const uint8_t*, int, int*);
    uint64_t (*lookup)(const char*, int);
    int (*alive)(uint64_t);
    void (*eligibility)(const uint64_t*, uint8_t*, int);
    int (*pose)(uint64_t, int, int, float*);
    int (*cast)(const RayQuery*, const RayResult**);
    int (*project)(uint64_t,const char*,int,float*);
};
extern const Api api;
bool runFrame(Frame& frame);
}
