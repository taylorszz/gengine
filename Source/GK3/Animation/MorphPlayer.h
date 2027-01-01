//
// MorphPlayer interpolates models from their current pose to a target animation frame.
// Used by StartMorphAnimation / StopMorphAnimation.
//
#pragma once
#include "Component.h"

#include <functional>
#include <vector>

#include "AABB.h"
#include "Matrix4.h"
#include "Quaternion.h"
#include "Vector3.h"

class Animation;
class GKObject;
class VertexAnimation;

class MorphPlayer : public Component
{
    TYPEINFO_SUB(MorphPlayer, Component);
public:
    MorphPlayer(Actor* owner);

    void Start(Animation* animation, int animStartFrame, int morphFrames, const std::function<void()>& finishCallback);
    void Stop(Animation* animation);
    void StopAll();

protected:
    void OnLateUpdate(float deltaTime) override;

private:
    struct MeshPose
    {
        Matrix4 meshToLocalMatrix = Matrix4::Identity;
        AABB aabb;
        std::vector<std::vector<Vector3>> submeshVertices;
    };

    struct MorphTarget
    {
        GKObject* object = nullptr;
        VertexAnimation* vertexAnimation = nullptr;
        bool absolute = false;
        Vector3 absolutePosition;
        Quaternion absoluteRotation;
        Vector3 startPosition;
        Quaternion startRotation;
        std::vector<MeshPose> startPose;
        std::vector<MeshPose> endPose;
    };

    struct MorphState
    {
        Animation* animation = nullptr;
        float duration = 0.0f;
        float timer = 0.0f;
        std::function<void()> finishCallback;
        std::vector<MorphTarget> targets;
    };

    std::vector<MorphState> mMorphs;

    static std::vector<MeshPose> CapturePose(GKObject* object);
    static std::vector<MeshPose> SamplePose(GKObject* object, VertexAnimation* animation, int frame);
    static void ApplyPose(GKObject* object, const std::vector<MeshPose>& from, const std::vector<MeshPose>& to, float t);
    void FinishMorph(size_t index, bool invokeCallback);
};
