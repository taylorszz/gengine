#include "SceneTestRunner.h"

#include <SDL.h>

#include "ActionManager.h"
#include "Animator.h"
#include "Camera.h"
#include "CharacterManager.h"
#include "Collisions.h"
#include "DialogueManager.h"
#include "GameCamera.h"
#include "GameProgress.h"
#include "GEngine.h"
#include "GKActor.h"
#include "GKObject.h"
#include "GMath.h"
#include "Heading.h"
#include "LineSegment.h"
#include "Loader.h"
#include "LocationManager.h"
#include "Log.h"
#include "Mesh.h"
#include "MeshRenderer.h"
#include "NVC.h"
#include "Renderer.h"
#include "Scene.h"
#include "SceneData.h"
#include "SceneManager.h"
#include "StringUtil.h"
#include "Timeblock.h"
#include "Walker.h"
#include "WalkerBoundary.h"

namespace
{
    enum class TestId
    {
        ChurchDoor,
        ChurchLookSkip,
        JeanDesk,
        OnCameraWarp,
        WaitedHang,
        CatPet,
        MuseumTalk,
        WalkStop,
        Finished
    };

    enum class Phase
    {
        Idle,
        LoadScene,
        WaitForScene,
        StartAction,
        WatchAction,
        Done
    };

    bool sRequested = false;
    bool sWatching = false;
    bool sHoldLogged = false;
    TestId sTest = TestId::ChurchDoor;
    Phase sPhase = Phase::Idle;
    int sExitCode = 1;
    uint32_t sPhaseStartMs = 0;
    int sSettleFrames = 0;
    bool sSetupApplied = false;
    bool sActionStarted = false;
    bool sEgoEnteredView = false;
    bool sSawWalk = false;
    bool sWalkCallbackFired = false;
    bool sSecondWalkIssued = false;
    Vector3 sLastEgoPosition;
    bool sHaveLastEgoPosition = false;
    Vector3 sWalkStartPosition;
    Vector3 sWalkDestPosition;
    int sWalkFrames = 0;
    bool sSkipIssued = false;
    bool sLookSkipPass = false;
    Vector3 sPositionBeforeSkip;
    Vector3 sCompletedLookPosition;
    bool sCatWarped = false;
    float sPrevShoeSeparation = 0.0f;
    bool sHaveShoeSeparation = false;
    bool sSawStride = false;
    int sFrozenFinishFrames = 0;

    const uint32_t kLoadTimeoutMs = 60000;
    const uint32_t kActionTimeoutMs = 90000;
    const float kMaxFrameMove = 40.0f;
    const int kWalkFramesBeforeSkip = 20;
    const float kOriginRadius = 30.0f;
    const float kLookMatchRadius = 20.0f;

    // The old walk-to-see path ended here, behind the church chair.
    const Vector3 kChairTrapPosition(-229.2f, 0.0f, 354.9f);

    // Camera over the lobby desk, facing Jean, matching the issue 72 repro.
    const Vector3 kJeanCamera(400.0f, 50.0f, 255.0f);

    // Open lobby floor. The camera looks at Gabe from the south, so a walk further south
    // leaves the view and the destination stays off camera.
    const Vector3 kLobbyWalkStart(80.0f, 0.0f, 400.0f);
    const Vector3 kLobbyWalkCamera(80.0f, 40.0f, 340.0f);
    const Vector3 kLobbyOffCameraDest(80.0f, 0.0f, 220.0f);
    const uint32_t kHangTimeoutMs = 8000;

    // Camera looking at the RC3 cat, matching the catwalk repro. Gabe starts by the church, off camera.
    const Vector3 kCatCamera(-107.0f, -44.6f, -1073.1f);
    const float kCatCameraYaw = -1.99f;
    const float kCatCameraPitch = 0.04f;
    const float kCatWarpMin = 200.0f;

    bool IsLobbyTest()
    {
        return sTest == TestId::JeanDesk || sTest == TestId::OnCameraWarp || sTest == TestId::WaitedHang;
    }

    bool IsChurchTest()
    {
        return sTest == TestId::ChurchDoor || sTest == TestId::ChurchLookSkip;
    }

    float FlatDistance(const Vector3& a, const Vector3& b)
    {
        Vector3 delta = a - b;
        delta.y = 0.0f;
        return delta.GetLength();
    }

    void LookAt(Scene* scene, const Vector3& cameraPos, const Vector3& target, float pitch)
    {
        GameCamera* gameCamera = scene->GetCamera();
        Vector3 toTarget = target - cameraPos;
        gameCamera->SetPosition(cameraPos);
        gameCamera->SetAngle(Math::Atan2(toTarget.x, toTarget.z), pitch);
    }

    void PlaceEgo(Scene* scene, const Vector3& desired)
    {
        GKActor* ego = scene->GetEgo();
        WalkerBoundary* boundary = scene->GetSceneData()->GetWalkerBoundary();
        Vector3 pos = boundary->FindNearestWalkablePosition(desired);
        pos.y = scene->GetFloorY(pos);
        ego->SetPosition(pos);
        ego->SnapToFloor();
    }

    void Fail(const char* reason)
    {
        Logf("SCENE TEST FAIL: %s", reason);
        Scene* scene = gSceneManager.GetScene();
        if(scene != nullptr)
        {
            scene->SetPaused(true);
        }
        sExitCode = 1;
        sPhase = Phase::Done;
    }

    void PassCurrent(const char* message)
    {
        Logf("SCENE TEST PASS: %s", message);
        if(sTest == TestId::ChurchDoor)
        {
            sTest = TestId::ChurchLookSkip;
        }
        else if(sTest == TestId::ChurchLookSkip)
        {
            sTest = TestId::JeanDesk;
        }
        else if(sTest == TestId::JeanDesk)
        {
            sTest = TestId::OnCameraWarp;
        }
        else if(sTest == TestId::OnCameraWarp)
        {
            sTest = TestId::WaitedHang;
        }
        else if(sTest == TestId::WaitedHang)
        {
            sTest = TestId::CatPet;
        }
        else if(sTest == TestId::CatPet)
        {
            sTest = TestId::MuseumTalk;
        }
        else if(sTest == TestId::MuseumTalk)
        {
            sTest = TestId::WalkStop;
        }
        else
        {
            sExitCode = 0;
            sPhase = Phase::Done;
            return;
        }

        sPhase = Phase::LoadScene;
        sPhaseStartMs = SDL_GetTicks();
        sSettleFrames = 0;
        sSetupApplied = false;
        sActionStarted = false;
        sEgoEnteredView = false;
        sSawWalk = false;
        sWalkCallbackFired = false;
        sSecondWalkIssued = false;
        sHaveLastEgoPosition = false;
        sWalkFrames = 0;
        sSkipIssued = false;
        sLookSkipPass = false;
        sCatWarped = false;
        sPrevShoeSeparation = 0.0f;
        sHaveShoeSeparation = false;
        sSawStride = false;
        sFrozenFinishFrames = 0;
    }

    bool TimedOut(uint32_t timeoutMs)
    {
        return SDL_GetTicks() - sPhaseStartMs > timeoutMs;
    }

    bool PointInFrustum(const Frustum& frustum, const Vector3& point)
    {
        // A zero-length segment is unreliable, so test a tiny segment through the point.
        Vector3 offset(0.5f, 0.0f, 0.0f);
        return Intersect::TestFrustumLineSegment(frustum, LineSegment(point - offset, point + offset));
    }

    bool EgoInFrustum(GKActor* ego, const Frustum& frustum)
    {
        LineSegment body(ego->GetPosition(), ego->GetHeadPosition());
        return Intersect::TestFrustumLineSegment(frustum, body);
    }

    bool DoorInFrustum(GKObject* door, const Frustum& frustum)
    {
        AABB bounds = door->GetAABB();
        if(PointInFrustum(frustum, bounds.GetCenter()))
        {
            return true;
        }

        Vector3 corners[8] = {
            Vector3(bounds.GetMin().x, bounds.GetMin().y, bounds.GetMin().z),
            Vector3(bounds.GetMin().x, bounds.GetMin().y, bounds.GetMax().z),
            Vector3(bounds.GetMin().x, bounds.GetMax().y, bounds.GetMin().z),
            Vector3(bounds.GetMin().x, bounds.GetMax().y, bounds.GetMax().z),
            Vector3(bounds.GetMax().x, bounds.GetMin().y, bounds.GetMin().z),
            Vector3(bounds.GetMax().x, bounds.GetMin().y, bounds.GetMax().z),
            Vector3(bounds.GetMax().x, bounds.GetMax().y, bounds.GetMin().z),
            Vector3(bounds.GetMax().x, bounds.GetMax().y, bounds.GetMax().z)
        };
        for(const Vector3& corner : corners)
        {
            if(PointInFrustum(frustum, corner))
            {
                return true;
            }
        }
        return false;
    }

    bool SceneReady()
    {
        if(Loader::IsLoading() || gSceneManager.IsSceneLoading())
        {
            return false;
        }
        Scene* scene = gSceneManager.GetScene();
        if(scene == nullptr || scene->GetEgo() == nullptr)
        {
            return false;
        }
        if(IsChurchTest())
        {
            return scene->GetSceneObjectByNoun("OFFICE_DOOR") != nullptr;
        }
        if(sTest == TestId::JeanDesk)
        {
            return scene->GetActorByNoun("JEAN") != nullptr;
        }
        if(sTest == TestId::CatPet)
        {
            return scene->GetSceneObjectByNoun("CAT") != nullptr;
        }
        if(sTest == TestId::MuseumTalk)
        {
            return scene->GetActorByNoun("GIRARD") != nullptr;
        }
        return true;
    }

    bool GabeEnteredDesk(Scene* scene, GKActor* ego)
    {
        Vector3 position = ego->GetPosition();
        int region = scene->GetSceneData()->GetWalkerBoundary()->GetRegionIndex(position);
        if(region == 255)
        {
            return true;
        }

        // The desk footprint is unwalkable. Guest-side talk position is about x=364.
        // Crossing x=372 at desk depth means he has walked into the desk.
        return position.x > 372.0f && position.z > 230.0f && position.z < 290.0f;
    }

    void BeginLoad()
    {
        sPhase = Phase::LoadScene;
        sPhaseStartMs = SDL_GetTicks();
        sSettleFrames = 0;
        sSetupApplied = false;
        sActionStarted = false;
        sEgoEnteredView = false;
        sSawWalk = false;
        sWalkCallbackFired = false;
        sSecondWalkIssued = false;
        sHaveLastEgoPosition = false;
        sWalkFrames = 0;
        sSkipIssued = false;
        sLookSkipPass = false;
        sCatWarped = false;
        sPrevShoeSeparation = 0.0f;
        sHaveShoeSeparation = false;
        sSawStride = false;
        sFrozenFinishFrames = 0;
    }
}

bool SceneTestRunner::IsRequested()
{
    return sRequested;
}

bool SceneTestRunner::IsWatching()
{
    return sWatching;
}

void SceneTestRunner::ParseCommandLine(int argc, char* argv[])
{
    for(int i = 1; i < argc; ++i)
    {
        if(StringUtil::EqualsIgnoreCase(argv[i], "--test"))
        {
            sRequested = true;
        }
        else if(StringUtil::EqualsIgnoreCase(argv[i], "--test-watch"))
        {
            sRequested = true;
            sWatching = true;
        }
    }
}

void SceneTestRunner::Start()
{
    if(!sRequested) { return; }

    sTest = TestId::ChurchDoor;
    sExitCode = 1;
    BeginLoad();
    if(sWatching)
    {
        Log("SCENE TEST: watching with the window visible");
    }
    Log("SCENE TEST: church door at CHU 110A");
}

void SceneTestRunner::Update()
{
    if(!sRequested || sPhase == Phase::Idle || sPhase == Phase::Done)
    {
        return;
    }

    if(sPhase == Phase::LoadScene)
    {
        if(IsLobbyTest())
        {
            if(sTest == TestId::JeanDesk)
            {
                Log("SCENE TEST: Jean desk talk at LBY 110A");
            }
            else if(sTest == TestId::OnCameraWarp)
            {
                Log("SCENE TEST: on-camera walk to an off-camera destination at LBY 110A");
            }
            else
            {
                Log("SCENE TEST: waited heading-less walk during another walk at LBY 110A");
            }
            gGameProgress.SetTimeblock(Timeblock("110A"));
            gLocationManager.SetLocation("HAL");
            gLocationManager.SetLocation("LBY");
            gSceneManager.LoadScene("LBY");
        }
        else if(sTest == TestId::CatPet)
        {
            Log("SCENE TEST: cat pet approach at RC3 110A");
            gGameProgress.SetTimeblock(Timeblock("110A"));
            gLocationManager.SetLocation("RC3");
            gSceneManager.LoadScene("RC3");
        }
        else if(sTest == TestId::MuseumTalk)
        {
            Log("SCENE TEST: Girard talk at MS2 110A");
            gGameProgress.SetTimeblock(Timeblock("110A"));
            gLocationManager.SetLocation("MS2");
            gSceneManager.LoadScene("MS2");
        }
        else if(sTest == TestId::WalkStop)
        {
            Log("SCENE TEST: walk stop at R25 110A");
            gGameProgress.SetTimeblock(Timeblock("110A"));
            gLocationManager.SetLocation("R25");
            gSceneManager.LoadScene("R25");
        }
        else
        {
            if(sTest == TestId::ChurchLookSkip)
            {
                Log(sLookSkipPass ? "SCENE TEST: church office door look, then ESC, at CHU 110A"
                                  : "SCENE TEST: church office door look at CHU 110A");
            }
            gGameProgress.SetTimeblock(Timeblock("110A"));
            gLocationManager.SetLocation("CHU");
            gSceneManager.LoadScene("CHU");
        }
        sPhase = Phase::WaitForScene;
        sPhaseStartMs = SDL_GetTicks();
        sSettleFrames = 0;
        sSetupApplied = false;
        return;
    }

    if(sPhase == Phase::WaitForScene)
    {
        if(TimedOut(kLoadTimeoutMs))
        {
            Fail(sTest == TestId::WalkStop ? "R25 did not finish loading" : (sTest == TestId::MuseumTalk ? "MS2 did not finish loading" : (sTest == TestId::CatPet ? "RC3 did not finish loading" : (IsLobbyTest() ? "lobby did not finish loading" : "church scene did not finish loading"))));
            return;
        }
        if(!SceneReady() || gActionManager.IsActionPlaying())
        {
            sSettleFrames = 0;
            return;
        }

        Scene* scene = gSceneManager.GetScene();
        if(!sSetupApplied)
        {
            if(sTest == TestId::JeanDesk)
            {
                if(!scene->InitEgoPosition("FR_HAL_L"))
                {
                    Fail("could not place Gabe by the lobby stairs");
                    return;
                }
                GKActor* jean = scene->GetActorByNoun("JEAN");
                GameCamera* gameCamera = scene->GetCamera();
                Vector3 toJean = jean->GetHeadPosition() - kJeanCamera;
                float yaw = Math::Atan2(toJean.x, toJean.z);
                gameCamera->SetPosition(kJeanCamera);
                gameCamera->SetAngle(yaw, -0.15f);
            }
            else if(sTest == TestId::OnCameraWarp || sTest == TestId::WaitedHang)
            {
                PlaceEgo(scene, kLobbyWalkStart);
                sWalkStartPosition = scene->GetEgo()->GetPosition();
                LookAt(scene, kLobbyWalkCamera, sWalkStartPosition, -0.2f);
                WalkerBoundary* boundary = scene->GetSceneData()->GetWalkerBoundary();
                Vector3 dest = (sTest == TestId::WaitedHang) ? Vector3(200.0f, 0.0f, 400.0f) : kLobbyOffCameraDest;
                sWalkDestPosition = boundary->FindNearestWalkablePosition(dest);
                sWalkDestPosition.y = scene->GetFloorY(sWalkDestPosition);
            }
            else if(sTest == TestId::CatPet)
            {
                if(!scene->InitEgoPosition("FR_CHU"))
                {
                    Fail("could not place Gabe by the church");
                    return;
                }
                GameCamera* gameCamera = scene->GetCamera();
                gameCamera->SetPosition(kCatCamera);
                gameCamera->SetAngle(kCatCameraYaw, kCatCameraPitch);
            }
            else if(sTest == TestId::MuseumTalk)
            {
                if(!scene->InitEgoPosition("FR_RC2"))
                {
                    Fail("could not place Gabe at the museum entrance");
                    return;
                }
                // Talking to Girard plays GabLTalk3a. When that enter animation finishes,
                // the callback starts the listen fidget, which starts another animation immediately.
                // Compact the active list so that start reallocates it.
                scene->GetAnimator()->SetCompactBeforeFinishCallbacks(true);
            }
            else if(sTest == TestId::WalkStop)
            {
                sWalkStartPosition = scene->GetEgo()->GetPosition();
                Vector3 cameraPos = sWalkStartPosition + Vector3(40.0f, 35.0f, 40.0f);
                LookAt(scene, cameraPos, sWalkStartPosition, -0.25f);
                WalkerBoundary* boundary = scene->GetSceneData()->GetWalkerBoundary();
                Vector3 dest = sWalkStartPosition + Vector3(0.0f, 0.0f, -70.0f);
                sWalkDestPosition = boundary->FindNearestWalkablePosition(dest);
                sWalkDestPosition.y = scene->GetFloorY(sWalkDestPosition);
            }
            else
            {
                // Place Gabe at the entrance. That position uses the FR_RC3 camera, which shows both him and the door.
                if(!scene->InitEgoPosition("FR_RC3"))
                {
                    Fail("could not place Gabe at the church entrance");
                    return;
                }
                scene->SetCameraPosition("FR_RC3");
            }
            sSetupApplied = true;
            sSettleFrames = 0;
            return;
        }

        ++sSettleFrames;
        if(sSettleFrames < 15)
        {
            return;
        }

        sPhase = Phase::StartAction;
        return;
    }

    Scene* scene = gSceneManager.GetScene();
    Camera* camera = gRenderer.GetCamera();
    if(scene == nullptr || scene->GetEgo() == nullptr || camera == nullptr)
    {
        Fail("scene or camera disappeared");
        return;
    }

    GKActor* ego = scene->GetEgo();
    Frustum frustum = camera->GetWorldSpaceViewFrustum();

    if(sPhase == Phase::StartAction)
    {
        if(sTest == TestId::OnCameraWarp)
        {
            if(!ego->IsActive() || !EgoInFrustum(ego, frustum))
            {
                Fail("Gabe is not in view before the off-camera walk");
                return;
            }
            if(PointInFrustum(frustum, sWalkDestPosition))
            {
                Fail("the walk destination is still in view");
                return;
            }
            sWalkCallbackFired = false;
            sSawWalk = false;
            sHaveLastEgoPosition = true;
            sLastEgoPosition = ego->GetPosition();
            ego->WalkToBestEffort(sWalkDestPosition, Heading::None, [](){ sWalkCallbackFired = true; });
            sPhase = Phase::WatchAction;
            sPhaseStartMs = SDL_GetTicks();
            Log("SCENE TEST: walking from the camera to an off-camera destination");
            return;
        }

        if(sTest == TestId::WaitedHang)
        {
            if(!ego->IsActive() || !EgoInFrustum(ego, frustum))
            {
                Fail("Gabe is not in view before the first walk");
                return;
            }
            WalkerBoundary* boundary = scene->GetSceneData()->GetWalkerBoundary();
            Vector3 nearby = boundary->FindNearestWalkablePosition(Vector3(100.0f, 0.0f, 410.0f));
            nearby.y = scene->GetFloorY(nearby);
            sWalkCallbackFired = false;
            sSecondWalkIssued = false;
            sSawWalk = false;
            sWalkStartPosition = ego->GetPosition();
            ego->WalkToBestEffort(nearby, Heading::FromDegrees(0.0f), nullptr);
            sPhase = Phase::WatchAction;
            sPhaseStartMs = SDL_GetTicks();
            Log("SCENE TEST: starting a walk before the waited interrupt");
            return;
        }

        if(sTest == TestId::ChurchLookSkip)
        {
            GKObject* door = scene->GetSceneObjectByNoun("OFFICE_DOOR");
            if(door == nullptr)
            {
                Fail("office door is missing");
                return;
            }
            if(!ego->IsActive() || !EgoInFrustum(ego, frustum))
            {
                Fail("Gabe is not in view before the office door look");
                return;
            }
            const Action* look = gActionManager.GetAction("OFFICE_DOOR", "LOOK");
            if(look == nullptr)
            {
                Fail("could not look at the office door");
                return;
            }
            scene->ExecuteAction(look);
            sWalkFrames = 0;
            sSkipIssued = false;
            sActionStarted = false;
            sPhase = Phase::WatchAction;
            sPhaseStartMs = SDL_GetTicks();
            Log("SCENE TEST: looking at OFFICE_DOOR");
            return;
        }

        if(sTest == TestId::CatPet)
        {
            GKObject* cat = scene->GetSceneObjectByNoun("CAT");
            if(cat == nullptr)
            {
                Fail("cat is missing");
                return;
            }
            if(!ego->IsActive() || EgoInFrustum(ego, frustum))
            {
                Fail("Gabe is still in view before the cat pet");
                return;
            }
            const Action* pet = gActionManager.GetAction("CAT", "PET");
            if(pet == nullptr)
            {
                Fail("could not pet the cat");
                return;
            }
            sWalkStartPosition = ego->GetPosition();
            sHaveLastEgoPosition = true;
            sLastEgoPosition = sWalkStartPosition;
            sSawWalk = false;
            sCatWarped = false;
            sEgoEnteredView = false;
            scene->ExecuteAction(pet);
            sPhase = Phase::WatchAction;
            sPhaseStartMs = SDL_GetTicks();
            Log("SCENE TEST: petting the cat");
            return;
        }

        if(sTest == TestId::MuseumTalk)
        {
            GKActor* girard = scene->GetActorByNoun("GIRARD");
            if(girard == nullptr)
            {
                Fail("Girard is missing");
                return;
            }
            const Action* talk = gActionManager.GetAction("GIRARD", "TALK");
            if(talk == nullptr)
            {
                Fail("could not talk to Girard");
                return;
            }
            sActionStarted = false;
            sEgoEnteredView = false;
            scene->ExecuteAction(talk);
            sPhase = Phase::WatchAction;
            sPhaseStartMs = SDL_GetTicks();
            Log("SCENE TEST: talking to Girard");
            return;
        }

        if(sTest == TestId::WalkStop)
        {
            if(!ego->IsActive())
            {
                Fail("Gabe is not active before the walk stop");
                return;
            }
            sWalkCallbackFired = false;
            sSawWalk = false;
            sHaveShoeSeparation = false;
            sSawStride = false;
            ego->WalkToBestEffort(sWalkDestPosition, Heading::None, [](){ sWalkCallbackFired = true; });
            sPhase = Phase::WatchAction;
            sPhaseStartMs = SDL_GetTicks();
            Log("SCENE TEST: walking Gabe to a nearby spot");
            return;
        }

        if(sTest == TestId::JeanDesk)
        {
            GKActor* jean = scene->GetActorByNoun("JEAN");
            if(jean == nullptr || !EgoInFrustum(jean, frustum))
            {
                Fail("Jean is not in view before the talk");
                return;
            }
            const Action* talk = gActionManager.GetAction("JEAN", "TALK");
            if(talk == nullptr)
            {
                Fail("could not talk to Jean");
                return;
            }
            scene->ExecuteAction(talk);
            sActionStarted = false;
            sSawWalk = false;
            sHaveLastEgoPosition = false;
            sPhase = Phase::WatchAction;
            sPhaseStartMs = SDL_GetTicks();
            Log("SCENE TEST: talking to Jean");
            return;
        }

        GKObject* door = scene->GetSceneObjectByNoun("OFFICE_DOOR");
        if(door == nullptr)
        {
            Fail("office door is missing");
            return;
        }
        if(!ego->IsActive() || !EgoInFrustum(ego, frustum))
        {
            Fail("Gabe is not in view before the door click");
            return;
        }
        if(!DoorInFrustum(door, frustum))
        {
            Fail("office door is not in view before the door click");
            return;
        }
        if(!gActionManager.ExecuteAction("OFFICE_DOOR", "OPEN"))
        {
            Fail("could not start OFFICE_DOOR OPEN");
            return;
        }

        sActionStarted = false;
        sEgoEnteredView = false;
        sHaveLastEgoPosition = false;
        sPhase = Phase::WatchAction;
        sPhaseStartMs = SDL_GetTicks();
        Log("SCENE TEST: opened OFFICE_DOOR");
        return;
    }

    if(sPhase != Phase::WatchAction)
    {
        return;
    }

    if(sTest == TestId::WalkStop)
    {
        const CharacterConfig* config = ego->GetConfig();
        MeshRenderer* meshRenderer = ego->GetMeshRenderer();
        if(config == nullptr || meshRenderer == nullptr)
        {
            Fail("Gabe has no walk meshes");
            return;
        }
        Mesh* leftShoe = meshRenderer->GetMesh(config->leftShoeAxesMeshIndex);
        Mesh* rightShoe = meshRenderer->GetMesh(config->rightShoeAxesMeshIndex);
        if(leftShoe == nullptr || rightShoe == nullptr)
        {
            Fail("Gabe shoe meshes are missing");
            return;
        }

        float separation = Math::Abs(leftShoe->GetMeshToLocalMatrix().GetTranslation().z - rightShoe->GetMeshToLocalMatrix().GetTranslation().z);
        if(ego->GetWalker()->IsWalking())
        {
            sSawWalk = true;
        }
        if(separation >= 16.0f)
        {
            sSawStride = true;
        }

        // A cut cycle jumps from a long stride to the stand pose in one frame.
        // Finishing the current stride brings that separation down gradually.
        if(sHaveShoeSeparation && sSawStride && (sPrevShoeSeparation - separation) > 14.0f && separation < 4.0f)
        {
            Logf("SCENE TEST: shoe separation jumped from %.1f to %.1f", sPrevShoeSeparation, separation);
            Fail("walk stop skipped the final stride and snapped to stand");
            return;
        }
        // Near the destination, the last stride still has to carry him. A pinned finish
        // leaves the walk animation playing while his position stays put.
        float frameMove = 0.0f;
        if(sHaveLastEgoPosition)
        {
            frameMove = FlatDistance(ego->GetPosition(), sLastEgoPosition);
        }
        sLastEgoPosition = ego->GetPosition();
        sHaveLastEgoPosition = true;
        if(ego->GetWalker()->IsWalking()
            && FlatDistance(ego->GetPosition(), sWalkDestPosition) <= 16.0f
            && sHaveShoeSeparation
            && Math::Abs(separation - sPrevShoeSeparation) > 1.0f
            && separation > 6.0f
            && frameMove < 0.15f)
        {
            ++sFrozenFinishFrames;
            if(sFrozenFinishFrames >= 4)
            {
                Fail("walk stop held Gabe in place while the stride was still finishing");
                return;
            }
        }
        else
        {
            sFrozenFinishFrames = 0;
        }

        sPrevShoeSeparation = separation;
        sHaveShoeSeparation = true;

        if(sWalkCallbackFired || (sSawWalk && !ego->GetWalker()->IsWalking()))
        {
            if(!sSawWalk)
            {
                Fail("Gabe reached the walk destination without walking");
                return;
            }
            if(!sSawStride)
            {
                Fail("Gabe never reached a walking stride");
                return;
            }
            if(separation > 6.0f)
            {
                Logf("SCENE TEST: walk ended with shoe separation %.1f", separation);
                Fail("walk ended before the feet came together");
                return;
            }
            if(FlatDistance(ego->GetPosition(), sWalkDestPosition) > 12.0f)
            {
                Fail("Gabe did not stop at the walk destination");
                return;
            }
            if(frameMove > 1.5f)
            {
                Fail("walk stop snapped onto the destination");
                return;
            }
            PassCurrent("walk stop, Gabe finished the stride and stood");
            return;
        }

        if(TimedOut(kActionTimeoutMs))
        {
            Fail("walk stop did not finish");
        }
        return;
    }

    if(sTest == TestId::MuseumTalk)
    {
        if(gActionManager.IsActionPlaying() || gDialogueManager.InConversation())
        {
            sActionStarted = true;
        }
        if(gDialogueManager.InConversation())
        {
            sEgoEnteredView = true;
        }
        if(sEgoEnteredView && !gActionManager.IsActionPlaying())
        {
            PassCurrent("Girard talk, conversation enter animation finished");
            return;
        }
        if(TimedOut(kActionTimeoutMs))
        {
            Fail("Girard talk did not start the conversation");
        }
        return;
    }

    if(sTest == TestId::CatPet)
    {
        Vector3 egoPosition = ego->GetPosition();
        float frameMove = 0.0f;
        if(sHaveLastEgoPosition)
        {
            Vector3 delta = egoPosition - sLastEgoPosition;
            delta.y = 0.0f;
            frameMove = delta.GetLength();
        }
        sLastEgoPosition = egoPosition;
        sHaveLastEgoPosition = true;

        if(ego->GetWalker()->IsWalking())
        {
            sSawWalk = true;
        }

        if(!sCatWarped)
        {
            if(frameMove > kMaxFrameMove)
            {
                if(EgoInFrustum(ego, frustum))
                {
                    Logf("SCENE TEST: Gabe warped into view at (%.1f, %.1f, %.1f)",
                        egoPosition.x, egoPosition.y, egoPosition.z);
                    Fail("Gabe warped into view instead of just outside the cat camera");
                    return;
                }
                if(FlatDistance(egoPosition, sWalkStartPosition) < kCatWarpMin)
                {
                    Fail("Gabe warped, but stayed near the church");
                    return;
                }
                sCatWarped = true;
                sSawWalk = ego->GetWalker()->IsWalking();
                Logf("SCENE TEST: Gabe warped to (%.1f, %.1f, %.1f) outside the cat camera",
                    egoPosition.x, egoPosition.y, egoPosition.z);
            }
            else if(FlatDistance(egoPosition, sWalkStartPosition) > 80.0f)
            {
                Logf("SCENE TEST: Gabe walked to (%.1f, %.1f, %.1f) without warping",
                    egoPosition.x, egoPosition.y, egoPosition.z);
                Fail("Gabe walked the whole path to the cat");
                return;
            }
        }
        else
        {
            if(EgoInFrustum(ego, frustum))
            {
                sEgoEnteredView = true;
            }
            if(frameMove > kMaxFrameMove && sEgoEnteredView)
            {
                Fail("Gabe jumped again after walking into the cat camera");
                return;
            }
        }

        if(TimedOut(kActionTimeoutMs))
        {
            Fail("cat pet did not finish");
            return;
        }

        if(!gActionManager.IsActionPlaying() && !ego->GetWalker()->IsWalking())
        {
            if(!sCatWarped)
            {
                Fail("Gabe reached the cat without warping near the camera");
                return;
            }
            if(!sSawWalk)
            {
                Fail("Gabe warped to the cat and never walked");
                return;
            }
            if(!sEgoEnteredView)
            {
                Fail("Gabe never walked into view for the cat pet");
                return;
            }
            PassCurrent("cat pet, Gabe warped near the camera and walked in");
        }
        return;
    }

    if(sTest == TestId::OnCameraWarp)
    {
        Vector3 egoPosition = ego->GetPosition();
        if(sHaveLastEgoPosition)
        {
            Vector3 delta = egoPosition - sLastEgoPosition;
            delta.y = 0.0f;
            if(delta.GetLength() > kMaxFrameMove)
            {
                Logf("SCENE TEST: Gabe moved %.1f units in one frame to (%.1f, %.1f, %.1f)",
                    delta.GetLength(), egoPosition.x, egoPosition.y, egoPosition.z);
                Fail("Gabe warped from an on-camera start to an off-camera destination");
                return;
            }
        }
        sLastEgoPosition = egoPosition;
        sHaveLastEgoPosition = true;

        if(ego->GetWalker()->IsWalking())
        {
            sSawWalk = true;
        }

        Vector3 fromStart = egoPosition - sWalkStartPosition;
        fromStart.y = 0.0f;
        Vector3 toDest = egoPosition - sWalkDestPosition;
        toDest.y = 0.0f;
        if(!sSawWalk && fromStart.GetLength() > kMaxFrameMove)
        {
            Logf("SCENE TEST: Gabe left the start without walking, now at (%.1f, %.1f, %.1f)",
                egoPosition.x, egoPosition.y, egoPosition.z);
            Fail("Gabe warped from an on-camera start to an off-camera destination");
            return;
        }

        if(sWalkCallbackFired || (sSawWalk && !ego->GetWalker()->IsWalking()))
        {
            if(!sSawWalk)
            {
                Fail("Gabe reached the off-camera destination without walking");
                return;
            }
            if(toDest.GetLength() > 25.0f)
            {
                Fail("Gabe did not finish the off-camera walk");
                return;
            }
            PassCurrent("on-camera start walked toward the off-camera destination");
            return;
        }

        if(TimedOut(kActionTimeoutMs))
        {
            Fail("off-camera walk did not finish");
        }
        return;
    }

    if(sTest == TestId::WaitedHang)
    {
        if(ego->GetWalker()->IsWalking())
        {
            sSawWalk = true;
        }

        if(!sSecondWalkIssued && sSawWalk && ego->GetWalker()->IsWalkingExceptTurn())
        {
            Vector3 walked = ego->GetPosition() - sWalkStartPosition;
            walked.y = 0.0f;
            if(walked.GetLength() > 8.0f)
            {
                LookAt(scene, Vector3(300.0f, 40.0f, 200.0f), Vector3(360.0f, 10.0f, 255.0f), -0.25f);
                ego->WalkToBestEffort(sWalkDestPosition, Heading::None, [](){ sWalkCallbackFired = true; });
                sSecondWalkIssued = true;
                sPhaseStartMs = SDL_GetTicks();
                Log("SCENE TEST: interrupted the walk with a waited heading-less walk");
            }
        }

        if(sSecondWalkIssued && sWalkCallbackFired)
        {
            PassCurrent("waited heading-less walk finished");
            return;
        }

        if(sSecondWalkIssued && TimedOut(kHangTimeoutMs))
        {
            Fail("waited heading-less walk never finished");
            return;
        }

        if(!sSecondWalkIssued && TimedOut(kActionTimeoutMs))
        {
            Fail("first walk never started");
        }
        return;
    }

    if(sTest == TestId::ChurchLookSkip)
    {
        if(!ego->IsActive())
        {
            Fail("Gabe became inactive after the look skip");
            return;
        }

        Vector3 position = ego->GetPosition();
        if(sSkipIssued && FlatDistance(position, Vector3::Zero) < kOriginRadius)
        {
            Logf("SCENE TEST: Gabe ended at (%.1f, %.1f, %.1f)", position.x, position.y, position.z);
            Fail("Gabe disappeared to the origin after skipping the office door look");
            return;
        }

        if(!sLookSkipPass)
        {
            if(gActionManager.IsActionPlaying() || ego->GetWalker()->IsWalking())
            {
                sActionStarted = true;
            }
            if(!sActionStarted || gActionManager.IsActionPlaying() || ego->GetWalker()->IsWalking())
            {
                if(TimedOut(kActionTimeoutMs))
                {
                    Fail("Gabe never finished looking at the office door");
                }
                return;
            }
            if(FlatDistance(position, Vector3::Zero) < kOriginRadius ||
               FlatDistance(position, kChairTrapPosition) < kLookMatchRadius)
            {
                Logf("SCENE TEST: Gabe ended at (%.1f, %.1f, %.1f)", position.x, position.y, position.z);
                Fail("Gabe finished the office door look behind the chair");
                return;
            }

            sCompletedLookPosition = position;
            sLookSkipPass = true;
            sPhase = Phase::LoadScene;
            sPhaseStartMs = SDL_GetTicks();
            sSetupApplied = false;
            sActionStarted = false;
            Logf("SCENE TEST: completed look at (%.1f, %.1f, %.1f)", position.x, position.y, position.z);
            return;
        }

        if(!sSkipIssued)
        {
            if(TimedOut(kActionTimeoutMs))
            {
                Fail("Gabe never started walking to look at the office door");
                return;
            }
            if(!ego->GetWalker()->IsWalking())
            {
                return;
            }

            ++sWalkFrames;
            if(sWalkFrames < kWalkFramesBeforeSkip)
            {
                return;
            }

            sPositionBeforeSkip = position;
            scene->SkipCurrentAction();
            sSkipIssued = true;
            sPhaseStartMs = SDL_GetTicks();
            return;
        }

        if(gActionManager.IsSkippingCurrentAction() || gActionManager.IsActionPlaying() || ego->GetWalker()->IsWalking())
        {
            if(TimedOut(kActionTimeoutMs))
            {
                Fail("office door look skip did not finish");
            }
            return;
        }

        if(FlatDistance(position, sPositionBeforeSkip) < 20.0f)
        {
            Fail("skipping the office door look did not move Gabe");
            return;
        }
        if(FlatDistance(position, kChairTrapPosition) < kLookMatchRadius)
        {
            Logf("SCENE TEST: Gabe ended at (%.1f, %.1f, %.1f)", position.x, position.y, position.z);
            Fail("skipping the office door look left Gabe behind the chair");
            return;
        }
        if(FlatDistance(position, sCompletedLookPosition) > kLookMatchRadius)
        {
            Logf("SCENE TEST: skip ended at (%.1f, %.1f, %.1f), look ended at (%.1f, %.1f, %.1f)",
                 position.x, position.y, position.z,
                 sCompletedLookPosition.x, sCompletedLookPosition.y, sCompletedLookPosition.z);
            Fail("skipping the office door look did not land where the look finished");
            return;
        }

        PassCurrent("church office door look skip, Gabe stayed where the look finished");
        return;
    }

    if(TimedOut(kActionTimeoutMs))
    {
        Fail(sTest == TestId::JeanDesk ? "Jean talk did not finish" : "door action did not finish");
        return;
    }

    if(sTest == TestId::JeanDesk)
    {
        if(!ego->IsActive())
        {
            Fail("Gabe became inactive during the Jean talk");
            return;
        }
        if(GabeEnteredDesk(scene, ego))
        {
            Vector3 position = ego->GetPosition();
            Logf("SCENE TEST: Gabe entered the desk at (%.1f, %.1f, %.1f)", position.x, position.y, position.z);
            Fail("Gabe walked through the desk");
            return;
        }
        if(ego->GetWalker()->IsWalking())
        {
            sSawWalk = true;
        }
        if(gActionManager.IsActionPlaying())
        {
            sActionStarted = true;
            return;
        }
        if(!sActionStarted)
        {
            // The approach walk can take a while when it is not skipped.
            return;
        }
        if(ego->GetWalker()->IsWalking())
        {
            return;
        }

        const ScenePosition* desk = scene->GetPosition("TO_DESK");
        Vector3 toDesk = ego->GetPosition() - desk->position;
        toDesk.y = 0.0f;
        if(toDesk.GetLength() > 25.0f)
        {
            Fail("Gabe did not stay at the desk");
            return;
        }
        PassCurrent("Jean talk, Gabe stayed off the desk");
        return;
    }

    GKObject* door = scene->GetSceneObjectByNoun("OFFICE_DOOR");
    if(door == nullptr)
    {
        Fail("office door is missing");
        return;
    }

    if(gActionManager.IsActionPlaying())
    {
        sActionStarted = true;
    }
    else if(sActionStarted)
    {
        if(!sEgoEnteredView)
        {
            Fail("Gabe never entered the view during the door action");
            return;
        }
        PassCurrent("church door open, Gabe stayed in view");
        return;
    }
    else if(SDL_GetTicks() - sPhaseStartMs > 5000)
    {
        Fail("door action never started");
        return;
    }
    else
    {
        return;
    }

    if(!ego->IsActive())
    {
        Fail("Gabe became inactive during the door action");
        return;
    }

    Vector3 egoPosition = ego->GetPosition();
    bool egoInView = EgoInFrustum(ego, frustum);
    bool doorInView = DoorInFrustum(door, frustum);

    // The opening skip may place him just outside the camera. After he has entered
    // the shot, a later jump while the door is still in view is a disappearance.
    // The later cut to FR_off is allowed to move him.
    if(sEgoEnteredView && doorInView && sHaveLastEgoPosition)
    {
        Vector3 delta = egoPosition - sLastEgoPosition;
        delta.y = 0.0f;
        if(delta.GetLength() > kMaxFrameMove)
        {
            Logf("SCENE TEST: Gabe moved %.1f units in one frame at (%.1f, %.1f, %.1f)",
                delta.GetLength(), egoPosition.x, egoPosition.y, egoPosition.z);
            Fail("Gabe jumped while the door was still in view");
            return;
        }
    }
    sLastEgoPosition = egoPosition;
    sHaveLastEgoPosition = true;

    if(egoInView)
    {
        sEgoEnteredView = true;
    }

    // While the door is still the shot, opening it must not take Gabe out of view.
    // He may start outside the frame and walk in. After the camera cuts away from
    // the door, this check stops.
    if(sEgoEnteredView && doorInView && !egoInView)
    {
        Logf("SCENE TEST: Gabe left the view at (%.1f, %.1f, %.1f)", egoPosition.x, egoPosition.y, egoPosition.z);
        Fail("Gabe disappeared while the door was still in view");
        return;
    }
}

bool SceneTestRunner::IsFinished()
{
    return sPhase == Phase::Done;
}

int SceneTestRunner::GetExitCode()
{
    return sExitCode;
}

bool SceneTestRunner::ShouldHoldOpen()
{
    if(!sWatching || sPhase != Phase::Done || sExitCode == 0)
    {
        return false;
    }
    if(!sHoldLogged)
    {
        sHoldLogged = true;
        Log("SCENE TEST: close the window to exit");
    }
    return true;
}
