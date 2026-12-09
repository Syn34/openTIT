// openTIT - Loading screen thread (zooming icon shown during boot and loads).
#pragma once
namespace agl { struct AglTextureImage; }
namespace sly {
extern bool g_loadingScreenRequest;   // 0x00F9CDE2: show the loading screen next frame
// Starts the loading thread and hands it the GPU context (0x000AC0F0).
void LoadingScreenStart(bool firstBoot);
// Stops the thread (after its minimum time and music) and takes the GPU
// context back (0x000AC478).
void LoadingScreenStop();
// Lazy set-up of the drawing (first boot) or of the music and GUI
// (0x000ABBE0).
void LoadingScreenInit(bool firstBoot);
// Application shut-down (0x000AC03C).
void LoadingScreenShutdown();
// Shows the loading screen GUI and gives it a render target of its own
// ("RenderTarget_LoadingScreenGUI", screen sized, orthographic) (0x000AC698).
void LoadingScreenPrepareGui();
// The image of that render target's copy, remembered for the system
// screens (0x000AC83C).
agl::AglTextureImage* LoadingScreenGuiImage();
// Polls the system once a second while the main thread blocks (0x000AC890).
void LoadingScreenPump();
// Body of the loading thread (0x000AD910).
void LoadingScreenThread();
}
