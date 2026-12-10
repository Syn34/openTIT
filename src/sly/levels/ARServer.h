// openTIT - AR debug server ("Art Capture" link to a handheld AR client).
//
// A debug network server (port 333, one client) the level code creates on
// demand (vtable 0x00B11D80, derived from gameplay::DebugNetServer). It
// renders the AR target view into the "RenderTarget_SlyAR" render target and
// exchanges target/capture packets with the client; a background thread
// ("Discover AR Server") looks for the client on the local network.
// The shared state lives in a global block (0x00F558C4..0x00F558E3).
#pragma once

#include "sly/gameplay/DebugNetServer.h"

#include <cstdint>

namespace agl { class AglRenderTarget; }

namespace sly {
namespace levels {

constexpr uint16_t kARServerPort = 0x14D;   // 333

// Global AR state (0x00F558C4).
struct ARState {
    const void* cameraSource = nullptr;      // 0x00F558C4 object whose matrix (+0x2F0) the view uses
    bool captured = false;                   // 0x00F558C8
    bool dirty = false;                      // 0x00F558C9 target info changed, resend
    int32_t targetId = -1;                   // 0x00F558CC
    agl::AglRenderTarget* renderTarget = nullptr;  // 0x00F558D0
    uint32_t sentCount = 0;                  // 0x00F558D4 queued entries already sent
    int16_t field_D8 = 0;                    // 0x00F558D8
    int16_t field_DA = 0;                    // 0x00F558DA
    int32_t field_DC = 0;                    // 0x00F558DC
    uint8_t field_E0 = 0;                    // 0x00F558E0
    bool resendRequested = false;            // 0x00F558E1
    uint8_t discoveredHost = 0;              // 0x00F558E2 last octet of the client found
    bool discoveryDone = false;              // 0x00F558E3
};
ARState& GetARState();

// Number of queued deferred requests (the queue 0x00F9CDA8, count +8); the
// server update sends the ones the client has not seen yet.
uint16_t ARQueuedCount();

class ARServer : public gameplay::DebugNetServer {
public:
    ARServer();
    ~ARServer() override;
    // Slot 2 (0x000A9768): lays out and animates the AR target images,
    // tracks the target (level, running job, tracked goal) and the
    // collectibles found for it, then serves up to ten 4-byte commands of
    // the client. The client is dropped when the keep-alive runs out.
    void Update(float dt) override;

    // +0x24 keep-alive countdown in updates: refreshed by every answered
    // command (600, 3600 or 90), counted down while nothing arrives.
    uint32_t keepAlive = 0;
};

// Forgets the queued entries (0x000A884C).
void ARResetQueue();
// Asks for the queued entries to be sent again if there are any (0x000A8868).
void ARRequestResend();
// Looks for the AR client on the local network (blocking, 0x000A88C0):
// the last octet of its address, 0 for none.
uint8_t DiscoverARClient();
// Starts the discovery thread (0x000A9670).
void ARStartDiscovery();
// Last octet of the discovered client, or -1 while discovery runs (0x000A96B8).
int ARDiscoveredHost();
// Byte order swap of a 32-bit value (0x000A96D8).
uint32_t ARSwap32(uint32_t value);
agl::AglRenderTarget* ARRenderTarget();        // 0x000AB93C
void ARSetCameraSource(const void* source);   // 0x000AB948
// While the HUD is enabled, ticks (with no time) and draws the three
// "InGame.ARTarget.Image*" GUI objects (0x000AB7B0).
void ARDrawTargetImages();

} // namespace levels
} // namespace sly
