#include "SceneTestRunner.h"

#include <SDL.h>

#include "ActionManager.h"
#include "Camera.h"
#include "Collisions.h"
#include "GEngine.h"
#include "GKActor.h"
#include "GKObject.h"
#include "LineSegment.h"
#include "Loader.h"
#include "Log.h"
#include "Renderer.h"
#include "SaveManager.h"
#include "Scene.h"
#include "SceneManager.h"
#include "StringUtil.h"

namespace
{
    enum class Phase
    {
        Idle,
        LoadSave,
        WaitForScene,
        StartAction,
        WatchAction,
        Done
    };

    bool sRequested = false;
    Phase sPhase = Phase::Idle;
    int sExitCode = 1;
    uint32_t sPhaseStartMs = 0;
    int sSettleFrames = 0;
    bool sActionStarted = false;
    bool sEgoEnteredView = false;
    Vector3 sLastEgoPosition;
    bool sHaveLastEgoPosition = false;

    const char* kSaveDescription = "church door ready to click";
    const char* kDoorNoun = "OFFICE_DOOR";
    const uint32_t kLoadTimeoutMs = 60000;
    const uint32_t kActionTimeoutMs = 90000;
    const float kMaxFrameMove = 40.0f;

    void Fail(const char* reason)
    {
        Logf("SCENE TEST FAIL: %s", reason);
        sExitCode = 1;
        sPhase = Phase::Done;
    }

    void Pass()
    {
        Log("SCENE TEST PASS: church door open, Gabe stayed in view");
        sExitCode = 0;
        sPhase = Phase::Done;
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
        return scene != nullptr && scene->GetEgo() != nullptr && scene->GetSceneObjectByNoun(kDoorNoun) != nullptr;
    }
}

bool SceneTestRunner::IsRequested()
{
    return sRequested;
}

void SceneTestRunner::ParseCommandLine(int argc, char* argv[])
{
    for(int i = 1; i < argc; ++i)
    {
        if(StringUtil::EqualsIgnoreCase(argv[i], "--test"))
        {
            sRequested = true;
        }
    }
}

void SceneTestRunner::Start()
{
    if(!sRequested) { return; }

    sPhase = Phase::LoadSave;
    sPhaseStartMs = SDL_GetTicks();
    sExitCode = 1;
    Log("SCENE TEST: church door ready to click");
}

void SceneTestRunner::Update()
{
    if(!sRequested || sPhase == Phase::Idle || sPhase == Phase::Done)
    {
        return;
    }

    if(sPhase == Phase::LoadSave)
    {
        gSaveManager.GetSaves();
        gSaveManager.Load(kSaveDescription);
        sPhase = Phase::WaitForScene;
        sPhaseStartMs = SDL_GetTicks();
        sSettleFrames = 0;
        return;
    }

    if(sPhase == Phase::WaitForScene)
    {
        if(TimedOut(kLoadTimeoutMs))
        {
            Fail("save did not finish loading");
            return;
        }
        if(!SceneReady())
        {
            sSettleFrames = 0;
            return;
        }

        // Let the camera and actors settle after the load.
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
    GKObject* door = scene->GetSceneObjectByNoun(kDoorNoun);
    if(door == nullptr)
    {
        Fail("office door is missing");
        return;
    }

    Frustum frustum = camera->GetWorldSpaceViewFrustum();

    if(sPhase == Phase::StartAction)
    {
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

        if(!gActionManager.ExecuteAction(kDoorNoun, "OPEN"))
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

    if(sPhase == Phase::WatchAction)
    {
        if(TimedOut(kActionTimeoutMs))
        {
            Fail("door action did not finish");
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
            Pass();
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
}

bool SceneTestRunner::IsFinished()
{
    return sPhase == Phase::Done;
}

int SceneTestRunner::GetExitCode()
{
    return sExitCode;
}
