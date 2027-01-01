#include "LookController.h"

#include "CharacterManager.h"
#include "FaceController.h"
#include "GKActor.h"
#include "GKObject.h"
#include "GMath.h"
#include "Heading.h"
#include "Matrix4.h"
#include "Mesh.h"
#include "MeshRenderer.h"
#include "Quaternion.h"
#include "Vector4.h"

#include <cctype>

TYPEINFO_INIT(LookController, Component, GENERATE_TYPE_ID)
{

}

LookController::LookController(Actor* owner) : Component(owner)
{
    mActor = static_cast<GKActor*>(owner);
}

void LookController::Glance(int percentX, int percentY, int durationMs, const std::function<void()>& finishCallback)
{
    mMode = Mode::Percent;
    mPercentX = static_cast<float>(percentX);
    mPercentY = static_cast<float>(percentY);
    mTargetObject = nullptr;
    mTargetActor = nullptr;
    StartLook(true, false, false, durationMs / 1000.0f, finishCallback);
}

void LookController::TurnHead(int percentX, int percentY, int durationMs, const std::function<void()>& finishCallback)
{
    mMode = Mode::Percent;
    mPercentX = static_cast<float>(percentX);
    mPercentY = static_cast<float>(percentY);
    mTargetObject = nullptr;
    mTargetActor = nullptr;
    StartLook(false, true, false, durationMs / 1000.0f, finishCallback);
}

void LookController::LookAtActor(GKActor* target, const std::string& componentsSpec, float durationSec)
{
    if(target == nullptr)
    {
        Cancel();
        return;
    }

    bool eyes = false;
    bool head = false;
    bool body = false;
    ParseComponents(componentsSpec, eyes, head, body);

    mMode = Mode::Target;
    mTargetActor = target;
    mTargetObject = target;
    mTargetPoint = target->GetHeadPosition();
    StartLook(eyes, head, body, durationSec, nullptr);
}

void LookController::LookAtObject(GKObject* target, const std::string& componentsSpec, float durationSec)
{
    if(target == nullptr)
    {
        Cancel();
        return;
    }

    bool eyes = false;
    bool head = false;
    bool body = false;
    ParseComponents(componentsSpec, eyes, head, body);

    mMode = Mode::Target;
    mTargetActor = target->IsA<GKActor>() ? static_cast<GKActor*>(target) : nullptr;
    mTargetObject = target;
    mTargetPoint = target->GetAABB().GetCenter();
    StartLook(eyes, head, body, durationSec, nullptr);
}

void LookController::LookAtPoint(const Vector3& point, const std::string& componentsSpec, float durationSec)
{
    bool eyes = false;
    bool head = false;
    bool body = false;
    ParseComponents(componentsSpec, eyes, head, body);

    mMode = Mode::Target;
    mTargetActor = nullptr;
    mTargetObject = nullptr;
    mTargetPoint = point;
    StartLook(eyes, head, body, durationSec, nullptr);
}

void LookController::Cancel()
{
    if(mMode == Mode::None && !mReturningToRest)
    {
        return;
    }

    FinishLook();
    mReturningToRest = true;
    mReturnTimer = 0.0f;
}

void LookController::OnUpdate(float deltaTime)
{
    if(mReturningToRest)
    {
        mReturnTimer += deltaTime;
        float t = Math::Clamp(mReturnTimer / 0.25f, 0.0f, 1.0f);
        mCurrentYaw = Math::Lerp(mCurrentYaw, 0.0f, t);
        mCurrentPitch = Math::Lerp(mCurrentPitch, 0.0f, t);
        mEyeOffset = Vector2::Lerp(mEyeOffset, Vector2::Zero, t);
        ApplyEyes();
        if(t >= 1.0f)
        {
            mReturningToRest = false;
            mUseEyes = false;
            mUseHead = false;
            mUseBody = false;
            mCurrentYaw = 0.0f;
            mCurrentPitch = 0.0f;
            mEyeOffset = Vector2::Zero;
            ApplyEyes();
        }
        return;
    }

    if(mMode == Mode::None) { return; }

    mTimer += deltaTime;
    UpdateDesiredAngles();

    const float kLookSpeed = 8.0f;
    float blend = Math::Clamp(deltaTime * kLookSpeed, 0.0f, 1.0f);
    mCurrentYaw = Math::Lerp(mCurrentYaw, mDesiredYaw, blend);
    mCurrentPitch = Math::Lerp(mCurrentPitch, mDesiredPitch, blend);
    ApplyEyes();

    if(mDuration >= 0.0f && mTimer >= mDuration)
    {
        FinishLook();
        mReturningToRest = true;
        mReturnTimer = 0.0f;
    }
}

void LookController::OnLateUpdate(float deltaTime)
{
    ApplyHead();
}

void LookController::StartLook(bool eyes, bool head, bool body, float durationSec, const std::function<void()>& finishCallback)
{
    if(mFinishCallback != nullptr)
    {
        std::function<void()> previous = mFinishCallback;
        mFinishCallback = nullptr;
        previous();
    }

    mUseEyes = eyes;
    mUseHead = head;
    mUseBody = body;
    mDuration = durationSec;
    mTimer = 0.0f;
    mFinishCallback = finishCallback;
    mReturningToRest = false;
    mReturnTimer = 0.0f;

    if(!mUseEyes && !mUseHead && !mUseBody)
    {
        mUseEyes = true;
        mUseHead = true;
    }

    UpdateDesiredAngles();

    if(mUseBody && mActor != nullptr)
    {
        Vector3 direction = GetTargetPoint() - mActor->GetPosition();
        direction.y = 0.0f;
        if(direction.GetLengthSq() > 0.0f)
        {
            mActor->TurnTo(Heading::FromDirection(direction), nullptr);
        }
    }
}

void LookController::ParseComponents(const std::string& componentsSpec, bool& eyes, bool& head, bool& body) const
{
    eyes = false;
    head = false;
    body = false;
    for(char c : componentsSpec)
    {
        char upper = static_cast<char>(toupper(static_cast<unsigned char>(c)));
        if(upper == 'A')
        {
            eyes = head = body = true;
        }
        else if(upper == 'E')
        {
            eyes = true;
        }
        else if(upper == 'H')
        {
            head = true;
        }
        else if(upper == 'B')
        {
            body = true;
        }
    }
}

void LookController::UpdateDesiredAngles()
{
    if(mMode == Mode::Percent)
    {
        PercentsToAngles(mPercentX, mPercentY, mDesiredYaw, mDesiredPitch);
        return;
    }

    if(mActor == nullptr) { return; }

    Vector3 target = GetTargetPoint();
    Vector3 origin = mActor->GetHeadPosition();
    Vector3 toTarget = target - origin;
    if(toTarget.GetLengthSq() <= 0.0001f)
    {
        mDesiredYaw = 0.0f;
        mDesiredPitch = 0.0f;
        return;
    }

    Vector3 facing = mActor->GetHeading().ToDirection();
    Vector3 right = Vector3::Cross(Vector3::UnitY, facing);
    float yawRadians = Math::Atan2(Vector3::Dot(toTarget, right), Vector3::Dot(toTarget, facing));
    float horiz = Math::Sqrt(toTarget.x * toTarget.x + toTarget.z * toTarget.z);
    float pitchRadians = Math::Atan2(toTarget.y, horiz);

    float yawDegrees = Math::ToDegrees(yawRadians);
    float pitchDegrees = Math::ToDegrees(pitchRadians);

    const CharacterConfig* config = mActor->GetConfig();
    Vector4 fov = config != nullptr ? config->headFov : Vector4(45.0f, 30.0f, 45.0f, 30.0f);
    if(fov.x == 0.0f && fov.y == 0.0f && fov.z == 0.0f && fov.w == 0.0f)
    {
        fov = Vector4(45.0f, 30.0f, 45.0f, 30.0f);
    }

    mDesiredYaw = Math::Clamp(yawDegrees, -fov.x, fov.z);
    mDesiredPitch = Math::Clamp(pitchDegrees, -fov.w, fov.y);
}

void LookController::ApplyEyes()
{
    if(mActor == nullptr || mActor->GetFaceController() == nullptr) { return; }

    Vector2 offset = Vector2::Zero;
    if(mUseEyes && (mMode != Mode::None || mReturningToRest))
    {
        const CharacterConfig* config = mActor->GetConfig();
        Vector2 maxLook(8.0f, 6.0f);
        if(config != nullptr && config->faceConfig != nullptr)
        {
            maxLook = config->faceConfig->maxEyeLookDistance;
        }

        Vector4 fov(45.0f, 30.0f, 45.0f, 30.0f);
        if(config != nullptr)
        {
            fov = config->headFov;
            if(fov.x == 0.0f && fov.y == 0.0f && fov.z == 0.0f && fov.w == 0.0f)
            {
                fov = Vector4(45.0f, 30.0f, 45.0f, 30.0f);
            }
        }

        float yawPercent = 0.0f;
        float pitchPercent = 0.0f;
        if(mMode == Mode::Percent)
        {
            yawPercent = Math::Clamp(mPercentX / 100.0f, -1.0f, 1.0f);
            pitchPercent = Math::Clamp(mPercentY / 100.0f, -1.0f, 1.0f);
        }
        else
        {
            if(mCurrentYaw >= 0.0f && fov.z != 0.0f) { yawPercent = mCurrentYaw / fov.z; }
            else if(mCurrentYaw < 0.0f && fov.x != 0.0f) { yawPercent = mCurrentYaw / fov.x; }

            if(mCurrentPitch >= 0.0f && fov.y != 0.0f) { pitchPercent = mCurrentPitch / fov.y; }
            else if(mCurrentPitch < 0.0f && fov.w != 0.0f) { pitchPercent = mCurrentPitch / fov.w; }
        }

        offset.x = yawPercent * maxLook.x / 4.0f;
        offset.y = -pitchPercent * maxLook.y / 4.0f;
        mEyeOffset = offset;
    }

    mActor->GetFaceController()->SetEyeLookOffset(mUseEyes || mReturningToRest ? mEyeOffset : Vector2::Zero);
}

void LookController::ApplyHead()
{
    if(mActor == nullptr || mActor->GetMeshRenderer() == nullptr) { return; }

    const CharacterConfig* config = mActor->GetConfig();
    if(config == nullptr || config->headMeshIndex < 0) { return; }

    Mesh* headMesh = mActor->GetMeshRenderer()->GetMesh(config->headMeshIndex);
    if(headMesh == nullptr) { return; }

    Matrix4 current = headMesh->GetMeshToLocalMatrix();
    bool looking = mUseHead || mReturningToRest;

    // If the animator resampled, or this is the first look frame, treat the current pose as the unlooked base.
    if(!mHaveHeadBase || !mHeadLookApplied || current != mLastAppliedHeadMatrix)
    {
        mBaseHeadMatrix = current;
        mHaveHeadBase = true;
    }

    if(!looking)
    {
        if(mHeadLookApplied)
        {
            headMesh->SetMeshToLocalMatrix(mBaseHeadMatrix);
            mHeadLookApplied = false;
        }
        return;
    }

    float yaw = mCurrentYaw;
    float pitch = mCurrentPitch;
    Matrix4 look = Matrix4::MakeRotateY(Math::ToRadians(yaw)) * Matrix4::MakeRotateX(Math::ToRadians(-pitch));
    mLastAppliedHeadMatrix = mBaseHeadMatrix * look;
    headMesh->SetMeshToLocalMatrix(mLastAppliedHeadMatrix);
    mHeadLookApplied = true;
}

void LookController::FinishLook()
{
    mMode = Mode::None;
    mTargetActor = nullptr;
    mTargetObject = nullptr;
    if(mFinishCallback != nullptr)
    {
        std::function<void()> callback = mFinishCallback;
        mFinishCallback = nullptr;
        callback();
    }
}

Vector3 LookController::GetTargetPoint() const
{
    if(mTargetActor != nullptr)
    {
        return mTargetActor->GetHeadPosition();
    }
    if(mTargetObject != nullptr)
    {
        return mTargetObject->GetAABB().GetCenter();
    }
    return mTargetPoint;
}

void LookController::PercentsToAngles(float percentX, float percentY, float& yawDegrees, float& pitchDegrees) const
{
    Vector4 fov(45.0f, 30.0f, 45.0f, 30.0f);
    if(mActor != nullptr && mActor->GetConfig() != nullptr)
    {
        fov = mActor->GetConfig()->headFov;
        if(fov.x == 0.0f && fov.y == 0.0f && fov.z == 0.0f && fov.w == 0.0f)
        {
            fov = Vector4(45.0f, 30.0f, 45.0f, 30.0f);
        }
    }

    yawDegrees = percentX >= 0.0f ? (percentX / 100.0f) * fov.z : (percentX / 100.0f) * fov.x;
    pitchDegrees = percentY >= 0.0f ? (percentY / 100.0f) * fov.y : (percentY / 100.0f) * fov.w;
}
