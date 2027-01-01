//
// Controls eye, head, and body look-ats for a GKActor.
// Used by Glance, TurnHead, and the Lookit* Sheep APIs.
//
#pragma once
#include "Component.h"

#include <functional>
#include <string>

#include "Matrix4.h"
#include "Vector2.h"
#include "Vector3.h"

class GKActor;
class GKObject;

class LookController : public Component
{
    TYPEINFO_SUB(LookController, Component);
public:
    LookController(Actor* owner);

    void Glance(int percentX, int percentY, int durationMs, const std::function<void()>& finishCallback);
    void TurnHead(int percentX, int percentY, int durationMs, const std::function<void()>& finishCallback);

    void LookAtActor(GKActor* target, const std::string& componentsSpec, float durationSec);
    void LookAtObject(GKObject* target, const std::string& componentsSpec, float durationSec);
    void LookAtPoint(const Vector3& point, const std::string& componentsSpec, float durationSec);
    void Cancel();

protected:
    void OnUpdate(float deltaTime) override;
    void OnLateUpdate(float deltaTime) override;

private:
    enum class Mode
    {
        None,
        Percent,
        Target
    };

    GKActor* mActor = nullptr;

    Mode mMode = Mode::None;
    bool mUseEyes = false;
    bool mUseHead = false;
    bool mUseBody = false;

    float mPercentX = 0.0f;
    float mPercentY = 0.0f;
    Vector3 mTargetPoint;
    GKObject* mTargetObject = nullptr;
    GKActor* mTargetActor = nullptr;

    float mDuration = -1.0f;
    float mTimer = 0.0f;
    std::function<void()> mFinishCallback;

    float mCurrentYaw = 0.0f;
    float mCurrentPitch = 0.0f;
    float mDesiredYaw = 0.0f;
    float mDesiredPitch = 0.0f;
    Vector2 mEyeOffset;

    bool mReturningToRest = false;
    float mReturnTimer = 0.0f;

    // Head look is applied after vertex animation sampling. Cache the unlooked pose so
    // repeated LateUpdates cannot accumulate rotation when the animator does not resample.
    Matrix4 mBaseHeadMatrix = Matrix4::Identity;
    Matrix4 mLastAppliedHeadMatrix = Matrix4::Identity;
    bool mHaveHeadBase = false;
    bool mHeadLookApplied = false;

    void StartLook(bool eyes, bool head, bool body, float durationSec, const std::function<void()>& finishCallback);
    void ParseComponents(const std::string& componentsSpec, bool& eyes, bool& head, bool& body) const;
    void UpdateDesiredAngles();
    void ApplyEyes();
    void ApplyHead();
    void FinishLook();
    Vector3 GetTargetPoint() const;
    void PercentsToAngles(float percentX, float percentY, float& yawDegrees, float& pitchDegrees) const;
};
