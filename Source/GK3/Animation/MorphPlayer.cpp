#include "MorphPlayer.h"

#include "Animation.h"
#include "AnimationNodes.h"
#include "GKObject.h"
#include "GMath.h"
#include "Heading.h"
#include "Mesh.h"
#include "MeshRenderer.h"
#include "Quaternion.h"
#include "SceneManager.h"
#include "Submesh.h"
#include "VertexAnimation.h"

TYPEINFO_INIT(MorphPlayer, Component, GENERATE_TYPE_ID)
{

}

MorphPlayer::MorphPlayer(Actor* owner) : Component(owner)
{

}

void MorphPlayer::Start(Animation* animation, int animStartFrame, int morphFrames, const std::function<void()>& finishCallback)
{
    if(animation == nullptr)
    {
        if(finishCallback != nullptr) { finishCallback(); }
        return;
    }

    Stop(animation);

    MorphState state;
    state.animation = animation;
    state.finishCallback = finishCallback;

    int framesPerSecond = animation->GetFramesPerSecond();
    if(framesPerSecond <= 0) { framesPerSecond = 15; }
    int frameCount = morphFrames > 0 ? morphFrames : 1;
    state.duration = static_cast<float>(frameCount) / static_cast<float>(framesPerSecond);

    Scene* scene = gSceneManager.GetScene();
    for(VertexAnimNode* node : animation->GetVertexAnimNodes())
    {
        if(node == nullptr || node->vertexAnimation == nullptr) { continue; }

        GKObject* object = scene != nullptr ? scene->GetSceneObjectByModelName(node->vertexAnimation->GetModelName()) : nullptr;
        if(object == nullptr || object->GetMeshRenderer() == nullptr) { continue; }

        object->StopAnimation(nullptr);

        MorphTarget target;
        target.object = object;
        target.vertexAnimation = node->vertexAnimation;
        target.absolute = node->absolute;
        Actor* modelActor = object->GetMeshRenderer()->GetOwner();
        target.startPosition = modelActor->GetPosition();
        target.startRotation = modelActor->GetRotation();
        if(node->absolute)
        {
            if(node->absoluteFromCurrentPose)
            {
                target.absolutePosition = target.startPosition;
                target.absoluteRotation = target.startRotation;
            }
            else
            {
                target.absolutePosition = node->CalcAbsolutePosition();
                float headingDegrees = node->absoluteWorldToModelHeading - node->absoluteModelToActorHeading;
                target.absoluteRotation = Heading::FromDegrees(headingDegrees).ToQuaternion();
            }
        }
        target.startPose = CapturePose(object);
        target.endPose = SamplePose(object, node->vertexAnimation, animStartFrame);
        state.targets.push_back(target);
    }

    if(state.targets.empty())
    {
        if(finishCallback != nullptr) { finishCallback(); }
        return;
    }

    mMorphs.push_back(state);
}

void MorphPlayer::Stop(Animation* animation)
{
    for(size_t i = 0; i < mMorphs.size(); ++i)
    {
        if(mMorphs[i].animation == animation)
        {
            FinishMorph(i, true);
            return;
        }
    }
}

void MorphPlayer::StopAll()
{
    while(!mMorphs.empty())
    {
        FinishMorph(0, true);
    }
}

void MorphPlayer::OnLateUpdate(float deltaTime)
{
    for(size_t i = 0; i < mMorphs.size();)
    {
        MorphState& morph = mMorphs[i];
        morph.timer += deltaTime;
        float t = morph.duration > 0.0f ? Math::Clamp(morph.timer / morph.duration, 0.0f, 1.0f) : 1.0f;

        for(MorphTarget& target : morph.targets)
        {
            if(target.object == nullptr) { continue; }
            ApplyPose(target.object, target.startPose, target.endPose, t);

            if(target.absolute && target.object->GetMeshRenderer() != nullptr)
            {
                Actor* modelActor = target.object->GetMeshRenderer()->GetOwner();
                Vector3 position = Vector3::Lerp(target.startPosition, target.absolutePosition, t);
                Quaternion rotation;
                Quaternion::Lerp(rotation, target.startRotation, target.absoluteRotation, t);
                modelActor->SetPosition(position);
                modelActor->SetRotation(rotation);
            }
        }

        if(t >= 1.0f)
        {
            FinishMorph(i, true);
        }
        else
        {
            ++i;
        }
    }
}

std::vector<MorphPlayer::MeshPose> MorphPlayer::CapturePose(GKObject* object)
{
    std::vector<MeshPose> poses;
    MeshRenderer* renderer = object->GetMeshRenderer();
    const std::vector<Mesh*>& meshes = renderer->GetMeshes();
    poses.resize(meshes.size());

    for(size_t i = 0; i < meshes.size(); ++i)
    {
        MeshPose& pose = poses[i];
        pose.meshToLocalMatrix = meshes[i]->GetMeshToLocalMatrix();
        pose.aabb = meshes[i]->GetAABB();

        const std::vector<Submesh*>& submeshes = meshes[i]->GetSubmeshes();
        pose.submeshVertices.resize(submeshes.size());
        for(size_t j = 0; j < submeshes.size(); ++j)
        {
            unsigned int vertexCount = submeshes[j]->GetVertexCount();
            pose.submeshVertices[j].reserve(vertexCount);
            for(unsigned int v = 0; v < vertexCount; ++v)
            {
                pose.submeshVertices[j].push_back(submeshes[j]->GetVertexPosition(static_cast<int>(v)));
            }
        }
    }
    return poses;
}

std::vector<MorphPlayer::MeshPose> MorphPlayer::SamplePose(GKObject* object, VertexAnimation* animation, int frame)
{
    std::vector<MeshPose> poses = CapturePose(object);
    MeshRenderer* renderer = object->GetMeshRenderer();
    const std::vector<Mesh*>& meshes = renderer->GetMeshes();

    for(size_t i = 0; i < meshes.size() && i < poses.size(); ++i)
    {
        VertexAnimationTransformPose transformSample = animation->SampleTransformPose(frame, static_cast<int>(i));
        if(transformSample.frameNumber >= 0)
        {
            poses[i].meshToLocalMatrix = transformSample.meshToLocalMatrix;
        }

        VertexAnimationAABBPose aabbPose = animation->SampleAABBPose(frame, static_cast<int>(i));
        if(aabbPose.frameNumber >= 0)
        {
            poses[i].aabb = aabbPose.aabb;
        }

        const std::vector<Submesh*>& submeshes = meshes[i]->GetSubmeshes();
        for(size_t j = 0; j < submeshes.size() && j < poses[i].submeshVertices.size(); ++j)
        {
            VertexAnimationVertexPose sample = animation->SampleVertexPose(frame, static_cast<int>(i), static_cast<int>(j));
            if(sample.frameNumber >= 0)
            {
                poses[i].submeshVertices[j] = sample.vertexPositions;
            }
        }
    }
    return poses;
}

void MorphPlayer::ApplyPose(GKObject* object, const std::vector<MeshPose>& from, const std::vector<MeshPose>& to, float t)
{
    MeshRenderer* renderer = object->GetMeshRenderer();
    if(renderer == nullptr) { return; }

    const std::vector<Mesh*>& meshes = renderer->GetMeshes();
    for(size_t i = 0; i < meshes.size(); ++i)
    {
        if(i >= from.size() || i >= to.size()) { continue; }

        Mesh* mesh = meshes[i];
        mesh->SetMeshToLocalMatrix(Matrix4::Lerp(from[i].meshToLocalMatrix, to[i].meshToLocalMatrix, t));
        mesh->SetAABB(to[i].aabb);

        const std::vector<Submesh*>& submeshes = mesh->GetSubmeshes();
        for(size_t j = 0; j < submeshes.size(); ++j)
        {
            if(j >= from[i].submeshVertices.size() || j >= to[i].submeshVertices.size()) { continue; }

            const std::vector<Vector3>& fromVerts = from[i].submeshVertices[j];
            const std::vector<Vector3>& toVerts = to[i].submeshVertices[j];
            size_t count = Math::Min(fromVerts.size(), toVerts.size());
            count = Math::Min(count, static_cast<size_t>(submeshes[j]->GetVertexCount()));
            for(size_t v = 0; v < count; ++v)
            {
                submeshes[j]->SetVertexPosition(static_cast<int>(v), Vector3::Lerp(fromVerts[v], toVerts[v], t));
            }
        }
    }
}

void MorphPlayer::FinishMorph(size_t index, bool invokeCallback)
{
    if(index >= mMorphs.size()) { return; }

    MorphState morph = mMorphs[index];
    mMorphs.erase(mMorphs.begin() + static_cast<int>(index));

    if(invokeCallback && morph.finishCallback != nullptr)
    {
        morph.finishCallback();
    }
}
