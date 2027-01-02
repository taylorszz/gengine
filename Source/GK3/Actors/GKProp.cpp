#include "GKProp.h"

#include "Billboard.h"
#include "GasPlayer.h"
#include "GMath.h"
#include "Material.h"
#include "Mesh.h"
#include "MeshRenderer.h"
#include "Model.h"
#include "PersistState.h"
#include "Quaternion.h"
#include "Renderer.h"
#include "Scene.h"
#include "SceneData.h"
#include "SceneManager.h"
#include "ShaderCache.h"
#include "Texture.h"
#include "VertexAnimator.h"

extern Mesh* quad;

TYPEINFO_INIT(GKProp, GKObject, 32)
{

}

GKProp::GKProp() : GKObject()
{
    mMeshRenderer = AddComponent<MeshRenderer>();
    mMeshRenderer->SetShader(ShaderCache::GetShader("LitTexture"));

    mVertexAnimator = AddComponent<VertexAnimator>();

    mGasPlayer = AddComponent<GasPlayer>();
}

GKProp::GKProp(Model* model) : GKProp()
{
    mMeshRenderer->SetModel(model);

    // Use the model's name as the name of the actor.
    // This is sometimes used for gameplay logic, so be careful about changing this!
    SetName(mMeshRenderer->GetModelName());

    // If this prop acts as a billboard, add the billboard component to it.
    if(model != nullptr && model->IsBillboard())
    {
        AddComponent<Billboard>();
    }
}

GKProp::GKProp(const SceneModel& modelDef) : GKProp(modelDef.model)
{
    SetNoun(modelDef.noun);
    SetVerb(modelDef.verb);

    // If it's a "gas prop", use provided gas as the fidget for the actor.
    if(modelDef.type == SceneModel::Type::GasProp)
    {
        mFidgetGas = modelDef.gas;
    }

    // If it should be hidden by default, hide it.
    SetActive(!modelDef.hidden);

    // If a fixed lighting color was specified, set it right away.
    if(modelDef.fixedLightingColor != Color32::Magenta)
    {
        SetFixedLightingColor(modelDef.fixedLightingColor);
    }

    if(modelDef.shadow && !modelDef.noShadow)
    {
        SetShadowEnabled(true);
    }
}

GKProp::~GKProp()
{
    delete mShadowActor;
}

void GKProp::CreateShadow()
{
    if(mShadowActor != nullptr) { return; }

    mShadowActor = new Actor(GetName() + "_Shadow");
    mShadowActor->SetRotation(Quaternion(Vector3::UnitX, Math::kPiOver2));

    MeshRenderer* shadowMeshRenderer = mShadowActor->AddComponent<MeshRenderer>();
    shadowMeshRenderer->SetMesh(quad);

    Material m(ShaderCache::GetShader("LightmapTexture"));
    m.SetDiffuseTexture(&Texture::White);
    m.SetTexture("uLightmap", gRenderer.LoadSceneTexture("SHADOW.BMP"));
    m.SetVector4("uLightmapScaleOffset", Vector4::One);
    m.SetFloat("uLightmapMultiplier", 2.1f);
    m.SetTranslucent(true);
    shadowMeshRenderer->SetMaterial(0, m);
}

void GKProp::SetShadowEnabled(bool enabled)
{
    mShadowEnabled = enabled;
    if(mShadowEnabled)
    {
        CreateShadow();
    }
    if(mShadowActor != nullptr)
    {
        mShadowActor->SetActive(mShadowEnabled && IsActive());
    }
}

void GKProp::OnActive()
{
    if(mShadowActor != nullptr)
    {
        mShadowActor->SetActive(mShadowEnabled);
    }
}

void GKProp::OnInactive()
{
    if(mShadowActor != nullptr)
    {
        mShadowActor->SetActive(false);
    }
}

void GKProp::OnLateUpdate(float deltaTime)
{
    if(!mShadowEnabled || mShadowActor == nullptr) { return; }

    Vector3 position = GetPosition();
    float floorHeight = position.y;
    Texture* floorTexture = nullptr;
    Scene* scene = gSceneManager.GetScene();
    if(scene != nullptr)
    {
        scene->GetFloorInfo(position, floorHeight, floorTexture);
    }

    mShadowActor->SetPosition(Vector3(position.x, floorHeight + 0.08f, position.z));

    AABB aabb = GetAABB();
    Vector3 size = aabb.GetSize();
    float shadowSize = Math::Max(size.x, size.z);
    if(shadowSize < 10.0f) { shadowSize = 10.0f; }
    mShadowActor->SetScale(Vector3(shadowSize, shadowSize, 1.0f));
}

void GKProp::Init(const SceneData& sceneData)
{
    // We can set these right away becuase props don't really move around the scene (but I guess they could though?).
    for(Material& material : mMeshRenderer->GetMaterials())
    {
        material.SetVector4("uLightPos", Vector4(sceneData.GetGlobalLightPosition(), 1.0f));

        // Only set ambient light color if not already set (due to fixed lighting color applied in constructor).
        if(material.GetColor("uAmbientColor") == nullptr)
        {
            material.SetColor("uAmbientColor", Color32(126, 126, 126));
        }
    }

    // Play this prop's GAS, if any.
    if(mFidgetGas != nullptr)
    {
        StartFidget(mFidgetGas);
    }
}

void GKProp::StartFidget(GAS* gas)
{
    mGasPlayer->Play(gas);
}

void GKProp::StartFidget()
{
    mGasPlayer->Play(mFidgetGas);
}

void GKProp::StopFidget(std::function<void()> callback)
{
    mGasPlayer->Stop(callback);
}

void GKProp::StartAnimation(VertexAnimParams& animParams)
{
    // Don't let a GAS anim override a non-GAS anim.
    if(animParams.fromAutoScript && mVertexAnimator->IsPlayingNotAutoscript()) { return; }

    // If this is not a GAS anim, pause any running GAS.
    if(!animParams.fromAutoScript)
    {
        mGasPlayer->Pause();
    }

    // Set anim stop callback.
    animParams.stopCallback = std::bind(&GKProp::OnVertexAnimationStop, this);

    // Start the animation.
    // Note that this will sample the first frame of the animation, updating the model's positions/rotations.
    mVertexAnimator->Start(animParams);

    // For absolute anims, position model exactly as specified.
    if(animParams.absolute)
    {
        SetPosition(animParams.absolutePosition);
        SetRotation(animParams.absoluteHeading.ToQuaternion());
    }
}

void GKProp::SampleAnimation(VertexAnimParams& animParams, int frame)
{
    // Sample the animation on the specified frame.
    mVertexAnimator->Sample(animParams.vertexAnimation, frame);

    // For absolute anims, position model exactly as specified.
    if(animParams.absolute)
    {
        SetPosition(animParams.absolutePosition);
        SetRotation(animParams.absoluteHeading.ToQuaternion());
    }
}

void GKProp::StopAnimation(VertexAnimation* anim)
{
    // NOTE: passing nullptr will stop ALL playing animations.
    mVertexAnimator->Stop(anim);
}

AABB GKProp::GetAABB() const
{
    return mMeshRenderer->GetAABB();
}

void GKProp::OnVertexAnimationStop()
{
    mGasPlayer->Resume();
}