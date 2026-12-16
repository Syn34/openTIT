// openTIT - The frame submission of the game world (0x00459100-0x0045A9B8):
// every frame the game thread records the frame's render work as passes.
// A pass is a block of the frame's call buffer (the calls the render thread
// replays) plus a view begun on the frame's draw list; at the end of the
// frame each pass flips to its other block. The passes, in order: the
// binocucom's two gadget views, the scene and world of the main view, the
// AR server's view, the 3D HUD background, the post-HUD 3D and 2D views,
// the GUI and the two 3D HUD layers.
#include "sly/game/SlyGame.h"

#include "agl/AglDisplay.h"
#include "agl/AglDrawList.h"
#include "agl/AglPostProc.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "agl/AglStencilShadow.h"
#include "agl/AglDrawBucket.h"
#include "agl/AglOutline.h"
#include "agl/AglParticleEmitter.h"
#include "agl/AglRenderQueue.h"
#include "agl/AglState.h"
#include "agl/AglInit.h"
#include "agl/AglShader.h"
#include <algorithm>
#include "ape/level/ApeGuiMovie.h"
#include "ape/world/ApeDrawObject.h"
#include "ape/world/ApeLightLink.h"
#include "ape/world/ApeObj.h"
#include "sly/game/hud/HudManager.h"
#include "ape/level/ApeGui.h"
#include "ape/level/ApeLevelScene.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeCallBuffer.h"
#include "sly/gameplay/WaveDistortion.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeRenderPasses.h"
#include "sly/SlyApp.h"
#include "sly/frame/FrameServices.h"
#include "sly/game/FxManager.h"
#include "sly/game/GameStateHooks.h"
#include "sly/game/SlyGameRender.h"
#include "sly/game/goals/JobManager.h"
#include "sly/gameplay/Lasers.h"
#include "sly/gameplay/Minigame.h"
#include "sly/levels/ARServer.h"
#include "sly/tuning/GameTuning.h"

namespace sly {

namespace entity {
class Entity;
void RunInstanceRenderLists(void* renderContext);
void RefreshEntityRender(Entity* entity, bool children);
} // namespace entity

namespace {

constexpr size_t kCallBufferSize = 0xA000;
// View masks handed to the draw list (the scene passes leave out bit 0,
// the projection record).
constexpr uint8_t kViewAll = 0xFF;
constexpr uint8_t kViewNoProjection = 0xFE;
// Sort tag of the pass records. NOTE: the console's calls carry none.
constexpr uint32_t kPassTag = 0;

// The passes (0x010BBE20..0x010BBFD8).
RenderPass g_passGui;            // 0x010BBE20 the GUI (callback list 10)
RenderPass g_passScene;          // 0x010BBE2C main view: entities and lasers
RenderPass g_passWorld;          // 0x010BBE38 main view: world objects, effects, minigame, water
RenderPass g_passGadget[2];      // 0x010BBE44 / 0x010BBE50 the binocucom's two views
RenderPass g_passAr;             // 0x010BBE5C the AR server's view
RenderPass g_passHudBackground;  // 0x010BBFA8 3D HUD behind the scene (callback list 6)
RenderPass g_passPostHud3d;      // 0x010BBFB4 post-HUD 3D (callback list 7)
RenderPass g_passHud3dA;         // 0x010BBFC0 3D HUD layer (callback list 9)
RenderPass g_passPostHud2d;      // 0x010BBFCC post-HUD 2D (callback list 8)
RenderPass g_passHud3dB;         // 0x010BBFD8 3D HUD layer (callback list 11)

// Per-frame record (0x010BBE0C, two entries and the index +0x10): the
// object a held frame shows and flag bit 7 "the gadget views drew".
struct FrameRecord {
    void* heldFrame = nullptr;
    uint8_t flags = 0;
};
struct FrameRecords {
    FrameRecord entries[2];
    uint8_t index = 0;
};
FrameRecords g_frameRecords;

FrameRecord& CurrentFrameRecord()
{
    return g_frameRecords.entries[g_frameRecords.index];
}

// End of frame: the other record becomes current and is cleared.
// @func 0x0078896C FrameRecords::Flip
void FlipFrameRecords(void* context)
{
    auto* records = static_cast<FrameRecords*>(context);
    records->index ^= 1;
    records->entries[records->index] = FrameRecord{};
}

void PassEndFrame(void* pass)
{
    static_cast<RenderPass*>(pass)->EndFrame();
}


agl::AglDrawList* FrameDrawList(SlyGame& game)
{
    return game.frameRing ? game.frameRing->current : nullptr;
}

} // namespace

// A pass that was used at least once flips at the end of the frame.
void QueuePassFlip(RenderPass& pass)
{
    if (pass.blocks)
        QueueEndOfFrameCallback(PassEndFrame, &pass);
}

// @func 0x00737278 RenderPass::EndFrame
void RenderPass::EndFrame()
{
    wasActive = active;
    active = false;
    view->previousList = view->list;
    view->previousStart = view->start;
    view->list = nullptr;
    view->start = 0;
    blocks->previous = blocks->current;
    blocks->current = blocks->current == &blocks->blocks[0] ? &blocks->blocks[1] : &blocks->blocks[0];
    *blocks->current = ape::DeferredBlock{};
}

// Opens `pass` on `view`: a call buffer block of the frame and a view of the
// frame's draw list (both created on the first use). While it is open the
// game world (+0x1285E8) and the GUI know where to record.
// @func 0x00459198 RenderPass::Begin
void RenderPass::Begin(agl::AglRenderTarget* target, uint8_t mask)
{
    if (!blocks) {
        blocks = new PassBlocks();
        blocks->current = &blocks->blocks[0];
        view = new PassView();
    }
    SlyGame& game = *g_game;
    FrameBufferPair* buffers = GetGameFrameBuffers();
    game.openPassBuffers = buffers;
    buffers->current->BeginBlock(*blocks->current);
    agl::AglDrawList* list = FrameDrawList(game);
    const size_t start = list ? list->BeginView(target, mask, kPassTag) : 0;
    view->list = list;
    view->start = start;
    ape::SetGuiDrawTarget(target);
    ape::SetGuiDrawListOverride(list);
    active = true;
}

// Closes the open pass.
// @func 0x00459100 RenderPass::End
void RenderPass::End()
{
    ape::SetGuiDrawTarget(nullptr);
    ape::SetGuiDrawListOverride(nullptr);
    SlyGame& game = *g_game;
    if (agl::AglDrawList* list = FrameDrawList(game))
        list->Marker(kPassTag);
    GetGameFrameBuffers()->current->EndBlock(*blocks->current);
    game.openPassBuffers = nullptr;
}

namespace {

// Runs callback list `list` inside `pass` on `view`, when the list has any.
void RunListPass(SlyGame& game, RenderPass& pass, agl::AglRenderTarget* view, int list)
{
    if (game.callbackLists[list].Count() != 0) {
        pass.Begin(view, kViewAll);
        game.RunCallbacks(list, 0.0f, false);
        pass.End();
    }
    QueuePassFlip(pass);
}

} // namespace

// The fixed camera of the 3D HUD views ("UI.3D.*"): stereo depth and
// strength, field of view and a view from the HUD camera position at the
// HUD target.
void SetHudCamera(SlyGame& game, agl::AglRenderTarget& view)
{
    view.stereoParams[0] = g_uI3D3DDepthOfScreen.Get();
    view.customStereo = true;
    view.stereoParams[1] = g_uI3D3DStrength.Get();
    view.SetFov(g_uI3DFOV.Get());
    const float* target = g_uI3DCameraTarget.Get();
    const ape::Vec3 at = {target[0], target[1], target[2], 0.0f};
    const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};
    ape::Matrix44 lookAt;
    ape::MatrixLookAt(lookAt, game.hudCameraPos, at, up);
    ape::Matrix34 viewMatrix;
    viewMatrix.xAxis = {lookAt.rows[0].x, lookAt.rows[0].y, lookAt.rows[0].z, 0.0f};
    viewMatrix.yAxis = {lookAt.rows[1].x, lookAt.rows[1].y, lookAt.rows[1].z, 0.0f};
    viewMatrix.zAxis = {lookAt.rows[2].x, lookAt.rows[2].y, lookAt.rows[2].z, 0.0f};
    viewMatrix.translation = {lookAt.rows[3].x, lookAt.rows[3].y, lookAt.rows[3].z, 0.0f};
    view.SetViewMatrix(viewMatrix);
    view.UpdateMatrices(false);
}

namespace {

// One of the binocucom's two views: its render target looks through the
// gadget's camera object (the camera's axes with X and Z turned around), a
// gradient fills the background, the view's entity is refreshed and the
// view's texture goes on the gadget's screen material.
// @func 0x0045A6F8 SlyGame::DrawGadgetView
void DrawGadgetView(SlyGame& game, agl::AglRenderTarget* view, void* gadget, uint32_t index, RenderPass& pass)
{
    if (!view || !gadget)
        return;
    if (const GadgetCamera* camera = GadgetViewCamera(gadget, index)) {
        const ape::Matrix34& m = camera->transform;
        ape::Matrix34 viewMatrix{};
        viewMatrix.xAxis = {-m.xAxis.x, m.yAxis.x, -m.zAxis.x, 0.0f};
        viewMatrix.yAxis = {-m.xAxis.y, m.yAxis.y, -m.zAxis.y, 0.0f};
        viewMatrix.zAxis = {-m.xAxis.z, m.yAxis.z, -m.zAxis.z, 0.0f};
        const ape::Vec3& p = m.translation;
        viewMatrix.translation = {-(p.x * viewMatrix.xAxis.x + p.y * viewMatrix.yAxis.x + p.z * viewMatrix.zAxis.x),
                                  -(p.x * viewMatrix.xAxis.y + p.y * viewMatrix.yAxis.y + p.z * viewMatrix.zAxis.y),
                                  -(p.x * viewMatrix.xAxis.z + p.y * viewMatrix.yAxis.z + p.z * viewMatrix.zAxis.z),
                                  0.0f};
        view->SetViewMatrix(viewMatrix);
        view->SetFov(camera->fov);
        view->SetNear(0.1f);
    }
    pass.Begin(view, kViewAll);
    uint8_t top[4];
    uint8_t bottom[4];
    GadgetViewGradient(gadget, index, top, bottom);
    game.DrawScreenGradient(view, top, bottom);
    if (entity::Entity* shown = GadgetViewEntity(gadget, index))
        entity::RefreshEntityRender(shown, true);
    if (agl::AglMaterial* screen = GadgetViewMaterial(gadget, index))
        screen->SetTexture(view->texture, 0);
    pass.End();
}

// The main view needs its post effects: the render hook asks for them,
// god rays or depth of field run (with post effects on), or the dark
// screen is on for a view drawn to the back buffer.
// @func 0x0045A09C SlyGame::MainViewNeedsPostEffects
bool MainViewNeedsPostEffects(SlyGame& game, agl::AglRenderTarget& view)
{
    (void)game;
    const bool postEffects = agl::GetDisplaySettings().postProcessEnabled;
    auto* godRays = static_cast<agl::AglGodRaysBase*>(view.postProc->effects[agl::AglPostProcChain::kGodRays]);
    agl::AglPostProcEffect* dof = view.postProc->effects[agl::AglPostProcChain::kDoF];
    const bool godRaysOn = godRays->IsActive() && (godRays->flags14 & 0x40);
    const bool dofOn = dof->IsActive();
    const bool darkScreen = (!view.surface || view.surface == agl::GetBackBuffer()) && g_gameDarkScreenEnabled.Get();
    return (view.field_100 & 1 && agl::IsRenderHookEnabled()) || ((godRaysOn || dofOn) && postEffects) || darkScreen;
}

// The main view (unless a held frame replaces it): the scene pass with the
// entities' render lists and the laser fields, then the world pass with the
// world objects, effects, job markers, the time source, the minigame's own
// drawing, the binocucom and the water.
// @func 0x0045A208 SlyGame::DrawMainView
void DrawMainView(SlyGame& game)
{
    void* held = game.HeldFrameObject();
    agl::AglRenderTarget* view = game.mainView;
    if (held)
        view->field_100 &= ~0x10;
    else
        view->field_100 |= 0x10;
    if (!held) {
        const bool postEffects = MainViewNeedsPostEffects(game, *view);
        view->flags = uint8_t((view->flags & ~0x10) | (postEffects ? 0x10 : 0));
        g_passScene.Begin(view, kViewNoProjection);
        entity::RunInstanceRenderLists(view);
        GetLaserManager()->UpdateFieldMaterials();
        g_passScene.End();

        g_passWorld.Begin(view, kViewNoProjection);
        ape::world::ForEachPassView(0, WorldObjectDrawCallback, true);
        game::GetFxManager()->UpdateEffects();
        HudDrawWorldElements();
        game::GetJobManager()->NotifyTrackedGoalLoaded();
        if (game.timeSource)
            TimeSourceDraw(game.timeSource);
        gameplay::Minigame* minigame = game.minigame;
        if (minigame && (minigame->runFlags & gameplay::Minigame::kRun_HudHidden))
            minigame->Slot12();
        if (minigame && (minigame->flags1C & 0x100)) {
            MinigameDrawView(minigame, view);
            QueueEndOfFrameCallback(MinigameEndFrame, minigame);
        }
        if (GadgetsActive())
            GadgetsDraw();
        if (!game.minigame || !(game.minigame->flags1C & 0x100))
            gameplay::RippleGridUpdate(game.mainView, nullptr, true);
        g_passWorld.End();
    }
    QueuePassFlip(g_passScene);
    QueuePassFlip(g_passWorld);
    CurrentFrameRecord().heldFrame = held;
}

// The 3D HUD behind the scene (callback list 6, only with a level scene),
// seen through the HUD camera.
// @func 0x00459E10 SlyGame::DrawHudBackground
void DrawHudBackground(SlyGame& game)
{
    agl::AglRenderTarget* view = game.hud3dView;
    if (game.levelWorld && game.levelWorld->scene) {
        SetHudCamera(game, *view);
        g_passHudBackground.Begin(view, kViewAll);
        game.RunCallbacks(6, 0.0f, false);
        g_passHudBackground.End();
    }
    QueuePassFlip(g_passHudBackground);
}

// The post-HUD 3D view (callback list 7) takes the main view's bloom,
// clip planes, aspect, field of view and camera.
// @func 0x00459B60 SlyGame::DrawPostHud3d
void DrawPostHud3d(SlyGame& game)
{
    agl::AglRenderTarget* view = game.postHud3dView;
    if (game.callbackLists[7].Count() != 0) {
        agl::AglRenderTarget* main = game.mainView;
        auto* bloom = static_cast<agl::AglBloomBase*>(view->postProc->effects[agl::AglPostProcChain::kBloom]);
        bloom->CopyBloomSettings(
            *static_cast<agl::AglBloomBase*>(main->postProc->effects[agl::AglPostProcChain::kBloom]));
        view->SetFar(main->zFar);
        view->SetNear(game.mainView->zNear);
        view->SetAspect(game.mainView->aspect);
        view->SetFov(game.mainView->fov * 57.295776f);
        view->SetViewMatrix(game.mainView->view);
        g_passPostHud3d.Begin(view, kViewAll);
        game.RunCallbacks(7, 0.0f, false);
        g_passPostHud3d.End();
    }
    QueuePassFlip(g_passPostHud3d);
}

// The post-HUD 2D view (callback list 8) through the HUD camera.
// @func 0x004598D0 SlyGame::DrawPostHud2d
void DrawPostHud2d(SlyGame& game)
{
    agl::AglRenderTarget* view = game.postHud2dView;
    if (game.callbackLists[8].Count() != 0) {
        SetHudCamera(game, *view);
        g_passPostHud2d.Begin(view, kViewAll);
        game.RunCallbacks(8, 0.0f, false);
        g_passPostHud2d.End();
    }
    QueuePassFlip(g_passPostHud2d);
}

// The GUI (with `draw` false only its 3D objects are kept up to date) and
// callback list 10.
// @func 0x004596E8 SlyGame::DrawGuiPass
void DrawGuiPass(SlyGame& game, bool draw)
{
    agl::AglRenderTarget* target = ape::GetGuiRenderTarget();
    g_passGui.Begin(target, kViewAll);
    ape::DrawGui(draw);
    game.RunCallbacks(10, 0.0f, false);
    g_passGui.End();
    QueuePassFlip(g_passGui);
}

// The two 3D HUD layers (callback lists 11 and 9) on the HUD 3D view.
// @func 0x00459500 SlyGame::DrawHud3dB
void DrawHud3dB(SlyGame& game)
{
    RunListPass(game, g_passHud3dB, game.hud3dView, 11);
}

// @func 0x00459308 SlyGame::DrawHud3dA
void DrawHud3dA(SlyGame& game)
{
    RunListPass(game, g_passHud3dA, game.hud3dView, 9);
}

} // namespace

// Records the frame's render work (nothing while frames tick without the
// render thread): the call buffer pair is created on the first frame; the
// passes follow (only the GUI on the front end's start screens); the frame
// record flips at the end of the frame.
// @func 0x0045A9B8 SlyGame::SubmitFrame
void SubmitFrame(SlyGame& game)
{
    if (!g_tickWithoutRenderOverlap) {
        if (!GetGameFrameBuffers()) {
            auto* buffers = new FrameBufferPair();
            for (ape::ApeCallBuffer** slot : {&buffers->first, &buffers->second}) {
                *slot = new ape::ApeCallBuffer();
                (*slot)->Init(new uint8_t[kCallBufferSize], kCallBufferSize);
            }
            buffers->current = buffers->first;
            buffers->previous = nullptr;
            SetGameFrameBuffers(buffers);
        }
        if (void* gadget = ActiveBinocucom()) {
            if (GadgetViewOpen(gadget)) {
                CurrentFrameRecord().flags |= 0x80;
                DrawGadgetView(game, game.gadgetViews[0], gadget, 0, g_passGadget[0]);
                DrawGadgetView(game, game.gadgetViews[1], gadget, 1, g_passGadget[1]);
            }
            QueuePassFlip(g_passGadget[0]);
            QueuePassFlip(g_passGadget[1]);
        }
        AiNotifyMainView(game.mainView);
        game.RunCallbacks(4, 0.0f, true);
        if ((g_gameStartScreensEnabled.Get() || g_gameLanguageSelectEnabled.Get()) && game.previousMainState == 0 &&
            game.GetState(0) == 0 && game.GetState(1) < 6) {
            DrawGuiPass(game, true);
            return;
        }
        if (game.HoldsFrame()) {
            DrawMainView(game);
        } else {
            WorldPrepareView(game.mainView);
            if (!game.logoMaterial)
                DrawMainView(game);
        }
        if (game.arServer) {
            g_passAr.Begin(levels::ARRenderTarget(), kViewAll);
            ARDrawTargets();
            g_passAr.End();
            QueuePassFlip(g_passAr);
        }
        DrawHudBackground(game);
        DrawPostHud3d(game);
        DrawPostHud2d(game);
        DrawGuiPass(game, !g_pendingRelease && !g_debugScreenShotMode.Get());
        DrawHud3dB(game);
        DrawHud3dA(game);
        game.RunCallbacks(5, 0.0f, false);
    }
    QueueEndOfFrameCallback(FlipFrameRecords, &g_frameRecords);
}

// ---------------------------------------------------------------------------
// Render thread: the views of the frame replay what the game thread
// recorded into the passes last frame.
// ---------------------------------------------------------------------------

namespace {

} // namespace

// Last frame's work of `pass`, if it was recorded: its part of the frame's
// draw list and its call buffer block.
void ReplayPass(const RenderPass& pass)
{
    if (!pass.wasActive)
        return;
    if (pass.view->previousStart != 0)
        agl::GetDrawList().AppendList(pass.view->previousList, uint32_t(pass.view->previousStart), kPassTag);
    if (pass.blocks->previous)
        GetGameFrameBuffers()->previous->ExecuteBlock(*pass.blocks->previous);
}

// A view that only shows `pass`. NOTE: the console hands StartView and
// FinishView the render copy (whose render copy is itself); the port's
// StartView takes the owner.
void DrawPassView(agl::AglRenderTarget* target, const RenderPass& pass)
{
    agl::StartView(target);
    ReplayPass(pass);
    agl::FinishView(target, nullptr);
}

namespace {

// The record the game thread finished last frame.
const FrameRecord& PreviousFrameRecord()
{
    return g_frameRecords.entries[g_frameRecords.index ^ 1];
}

// Set once a frame was drawn (0x010BD6C0). NOTE: nothing reads it here.
bool g_frameDrawn = false;

// drawScene of the HUD 3D view while its second layer is drawn.
void SetHudDrawScene(agl::AglRenderTarget* target, void (*drawScene)())
{
    target->renderCopy->drawScene = drawScene;
}

} // namespace

// @func 0x0045717C SlyGame::DrawSceneView
void DrawSceneView(SlyGame& game, agl::AglRenderTarget* target)
{
    void* held = PreviousFrameRecord().heldFrame;
    agl::StartView(target);
    if (held) {
        static_cast<ape::GuiMovie*>(held)->Draw();
    } else {
        ReplayPass(g_passScene);
        if (game.levelWorld)
            game.levelWorld->RenderScene();
        ReplayPass(g_passWorld);
    }
    agl::FinishView(target, nullptr);
}

// @func 0x004586E8 MarkFirstFrameDrawn
void MarkFirstFrameDrawn()
{
    if (!g_frameDrawn)
        g_frameDrawn = true;
}

// Only while a binocucom exists, its views drew last frame and one of the
// two gadget passes was recorded.
// @func 0x00458710 SlyGame::DrawGadgetViews
void DrawGadgetViews(SlyGame& game)
{
    const bool gadgetExists = ActiveBinocucom() != nullptr;
    const bool viewsDrew = (PreviousFrameRecord().flags & 0x80) != 0;
    const bool recorded = g_passGadget[0].wasActive || g_passGadget[1].wasActive;
    if (!(gadgetExists && viewsDrew && recorded))
        return;
    ape::world::UpdateLightLinks();
    for (int i = 0; i < 2; ++i) {
        if (game.gadgetViews[i] && ActiveBinocucom())
            DrawPassView(game.gadgetViews[i], g_passGadget[i]);
    }
}

// The order of the views: the scene (split screen views, or the main view,
// or the minigame's views), the AR view (unless the HUD element type 0x200
// is showing its object), the 3D HUD background drawn into the dynamic
// object view of the HUD 3D target, the post-HUD 3D and 2D views, the GUI
// on the display, then the two 3D HUD layers (the second one with the plain
// HUD scene draw). On the start screens only the logo (or the cleared split
// views) and the GUI are drawn.
// @func 0x00457BFC SlyGame::DrawMainViews
void DrawMainViews(SlyGame& game)
{
    agl::AglRenderTarget* display = ape::GetGuiRenderTarget();
    const bool startScreens = (g_gameStartScreensEnabled.Get() || g_gameLanguageSelectEnabled.Get()) &&
                              game.previousMainState == 0 && game.GetState(0) == 0 && game.GetState(1) < 6;
    if (startScreens) {
        if (game.splitScreenCount == 0) {
            agl::StartView(game.mainView);
            // The tint is the engine colour 0x01164CA0 (white).
            const uint8_t color[4] = {0xFF, 0xFF, 0xFF, game.logoAlpha};
            game.DrawScreenQuad(game.mainView, game.logoMaterial, color);
            agl::FinishView(game.mainView, nullptr);
        } else {
            for (uint32_t i = 0; i < game.splitScreenCount; ++i) {
                agl::StartView(game.splitViews[i]);
                agl::FinishView(game.splitViews[i], nullptr);
            }
        }
        DrawPassView(display, g_passGui);
        return;
    }

    // The scene.
    const bool held = game.HoldsFrame();
    if (!held)
        RenderInstancePassViews();
    if (!held && game.splitScreenCount != 0) {
        game.SetSplitScreen(game.splitScreenCount);
        for (uint32_t i = 0; i < game.splitScreenCount; ++i)
            DrawSceneView(game, game.splitViews[i]);
    } else if (game.minigame && (game.minigame->flags1C & 0x100)) {
        MinigameRenderViews(game.minigame, game.mainView);
    } else {
        DrawSceneView(game, game.mainView);
        levels::ARSetCameraSource(game.mainView);
    }

    if (game.arServer) {
        hud::HudObject* element = hud::FindActiveType200();
        const bool elementShown = element && element->object && element->object->IsVisible();
        if (!elementShown)
            DrawPassView(levels::ARRenderTarget(), g_passAr);
    }

    // The 3D HUD behind the scene goes into the HUD view's dynamic objects.
    if (game.levelWorld && game.levelWorld->scene) {
        agl::AglRenderTarget* hud = game.hud3dView;
        ape::world::BeginDynamicObjectView(hud);
        ape::world::DrawVisibleDynamicObjects();
        ReplayPass(g_passHudBackground);
        ape::world::EndDynamicObjectView(hud);
    }
    if (g_passPostHud3d.wasActive)
        DrawPassView(game.postHud3dView, g_passPostHud3d);
    // NOTE: the console copies the frame into its stereo / HUD output
    // surface here (0x0053BC14); the PC has no such surface.
    if (g_passPostHud2d.wasActive)
        DrawPassView(game.postHud2dView, g_passPostHud2d);
    DrawPassView(display, g_passGui);

    agl::AglRenderTarget* hud = game.hud3dView;
    if (g_passHud3dB.wasActive) {
        SetHudDrawScene(hud, &DrawHudLayerScene);
        DrawPassView(hud, g_passHud3dB);
        SetHudDrawScene(hud, &HudViewDrawScene);
    }
    if (g_passHud3dA.wasActive)
        DrawPassView(hud, g_passHud3dA);
}

// ---------------------------------------------------------------------------
// drawScene functions. The buckets are drawn by index (AglInit.cpp's
// creation order).
// ---------------------------------------------------------------------------

namespace {

enum SceneBucket : int {
    kBucket_Opaque = 0,
    kBucket_Panorama = 1,
    kBucket_PreShadow = 2,
    kBucket_Translucent0 = 3,
    kBucket_Translucent1 = 4,
    kBucket_Translucent2 = 5,
    kBucket_ZTranslucent = 6,
    kBucket_Effects1 = 9,
    kBucket_PostShadow1 = 10,
    kBucket_PostShadow2 = 11,
    kBucket_UI = 12,
    kBucket_PostPrim = 13,
};

void DrawBucket(int index)
{
    if (agl::AglDrawBucket* bucket = agl::GetSceneBucket(index))
        bucket->Draw();
}

constexpr uint32_t kClearColorDepth = 1;
constexpr uint32_t kRunAllPostEffects = 0xFFFFFFFFu;

void ClearView()
{
    agl::ClearTargets(1.0f, kClearColorDepth, 0xFFFFFFFFu, 0, 0xFF);
}

// The opaque part of a scene: opaque, panorama, pre-shadow and the two
// post-shadow buckets.
void DrawOpaqueBuckets()
{
    DrawBucket(kBucket_Opaque);
    DrawBucket(kBucket_Panorama);
    DrawBucket(kBucket_PreShadow);
    DrawBucket(kBucket_PostShadow1);
    DrawBucket(kBucket_PostShadow2);
}

} // namespace

// @func 0x0048C948 DrawFullScene
void DrawFullScene()
{
    ClearView();
    DrawOpaqueBuckets();
    if (LevelOutlinesLate()) {
        DrawBucket(kBucket_Translucent0);
        DrawBucket(kBucket_Translucent1);
        DrawBucket(kBucket_ZTranslucent);
        agl::GetOutlineSystem().Draw();
        DrawBucket(kBucket_Translucent2);
    } else {
        DrawBucket(kBucket_Translucent0);
        agl::GetOutlineSystem().Draw();
        DrawBucket(kBucket_Translucent1);
        DrawBucket(kBucket_Translucent2);
        DrawBucket(kBucket_ZTranslucent);
    }
    agl::CallRenderHook();
    DrawBucket(kBucket_Effects1);
    DrawBucket(kBucket_UI);
    agl::DrawSpriteEmitters(3);
    agl::ReplayMainDrawList();
    DrawBucket(kBucket_PostPrim);
    if (agl::AglRenderTarget* view = agl::GetRenderingView())
        view->RunPostProcess(kRunAllPostEffects);
}

// @func 0x0048C874 DrawRendererScene
// The renderer's own full scene draw (the System Cracker's bottom layer).
// NOTE: on the console this only calls agl's scene draw 0x00518E78 (not
// ported, interleaved with SPU jobs); it draws the same buckets as the
// game's full scene draw, which stands in for it here.
void DrawRendererScene()
{
    DrawFullScene();
}

// @func 0x0048C8A0 DrawHudLayerScene
void DrawHudLayerScene()
{
    ClearView();
    agl::ReplayMainDrawList();
    DrawBucket(kBucket_UI);
}

// Like the full scene without the clear, the render hook and the sprite
// emitters; the depth bias is switched off before the translucent buckets
// and again before the effects (inlined zero depth bias), and the UI comes
// after the post-processing.
// @func 0x0049B008 DrawGadgetScene
void DrawGadgetScene()
{
    DrawOpaqueBuckets();
    agl::GetOutlineSystem().Draw();
    agl::Cmd().SetPolygonOffset(false, 0.0f, 0.0f);
    DrawBucket(kBucket_Translucent0);
    DrawBucket(kBucket_Translucent1);
    DrawBucket(kBucket_Translucent2);
    agl::Cmd().SetPolygonOffset(false, 0.0f, 0.0f);
    DrawBucket(kBucket_Effects1);
    agl::ReplayMainDrawList();
    DrawBucket(kBucket_PostPrim);
    if (agl::AglRenderTarget* view = agl::GetRenderingView())
        view->RunPostProcess(kRunAllPostEffects);
    DrawBucket(kBucket_UI);
}

// "Game.DarkScreen.*" values (sly/tuning/GameTuning.cpp).
extern ape::TuningFloat g_gameDarkScreenDistance;
extern ape::TuningFloat g_gameDarkScreenRamp;
extern ape::TuningFloat g_gameDarkScreenMinValue;

// @func 0x00466208 SetupDarkScreenPass
// Blending keeps the frame scaled by the program's alpha; the eye depth is
// the only texture. Constant 0 holds the camera's depth range, constant 1
// the distance (>= 0), the ramp (>= 1e-5) and the minimum value (0..1).
// NOTE: the console binds no program here; the dark screen programs are
// loaded by the post-process code.
void SetupDarkScreenPass(SlyGame& game)
{
    agl::gpu::CommandList& cmd = agl::Cmd();
    cmd.SetDepthMask(false);
    cmd.SetDepthTestEnable(false);
    cmd.SetCullFaceEnable(false);
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(agl::gpu::BlendFactor::SrcAlpha, agl::gpu::BlendFactor::SrcAlpha,
                     agl::gpu::BlendFactor::Zero, agl::gpu::BlendFactor::One);
    cmd.SetBlendEquation(agl::gpu::BlendEquation::Add, agl::gpu::BlendEquation::Add);
    agl::BindTexture(agl::GetEyeDepthImage(), 0, 0);

    const agl::AglRenderTarget* camera = game.mainView->renderCopy;
    const float zNear = camera->zNear;
    const float zFar = camera->zFar;
    const float depthParams[4] = { zNear, zFar, 1.0f / zNear, (zNear - zFar) / (zFar * zNear) };
    agl::SetShaderConstant(0, depthParams);

    const float distance = std::max(g_gameDarkScreenDistance.Get(), 0.0f);
    const float ramp = std::max(g_gameDarkScreenRamp.Get(), 1e-5f);
    float minValue = g_gameDarkScreenMinValue.Get();
    if (minValue > 1.0f)
        minValue = 1.0f;
    if (minValue < 0.0f)
        minValue = 0.0f;
    const float params[4] = { distance, ramp, minValue, 0.0f };
    agl::SetShaderConstant(1, params);

    agl::CommitDrawState();
    agl::SetDefault3DState();
    agl::InvalidateRenderState();
}

// @func 0x00466574 DrawPostProcessOverlays
void DrawPostProcessOverlays()
{
    if (g_gameDarkScreenEnabled.Get())
        SetupDarkScreenPass(*g_game);
    gameplay::RippleGridExecute();
}

} // namespace sly
