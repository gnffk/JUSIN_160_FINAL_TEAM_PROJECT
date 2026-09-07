#include "pch.h"
#include "AnimationObject.h"

#include "ComAnimator.h"
#include "ComModelInstance.h"
#include "GameInstance.h"

NS_USING(Engine)

namespace
{
	struct ANIMATION_CULLING_DEBUG_STATS
	{
		uint64_t iFrame{};
		uint32_t iTested{};
		uint32_t iMainVisible{};
		uint32_t iShadowVisible{};
		uint32_t iMainAndShadowVisible{};
		uint32_t iShadowOnlyVisible{};
		uint32_t iFullyCulled{};
	};

	ANIMATION_CULLING_DEBUG_STATS g_AnimationCullingStats{};

	void RecordCullingResult(_bool bMainVisible, _bool bShadowVisible)
	{
		const uint64_t iCurrentFrame = CGameInstance::Get().GetFrameCnt();
		if (g_AnimationCullingStats.iFrame != iCurrentFrame)
		{
			g_AnimationCullingStats = {};
			g_AnimationCullingStats.iFrame = iCurrentFrame;
		}

		++g_AnimationCullingStats.iTested;
		g_AnimationCullingStats.iMainVisible += bMainVisible ? 1u : 0u;
		g_AnimationCullingStats.iShadowVisible += bShadowVisible ? 1u : 0u;
		g_AnimationCullingStats.iMainAndShadowVisible += bMainVisible && bShadowVisible ? 1u : 0u;
		g_AnimationCullingStats.iShadowOnlyVisible += !bMainVisible && bShadowVisible ? 1u : 0u;
		g_AnimationCullingStats.iFullyCulled += !bMainVisible && !bShadowVisible ? 1u : 0u;
	}
}

CAnimationObject::CAnimationObject(): CGameObject{}
{
}

CAnimationObject::CAnimationObject(const CAnimationObject& Prototype): CGameObject{ Prototype }
{


}

CAnimationObject::~CAnimationObject()
{
}

HRESULT CAnimationObject::Initialize(
	void* pArg)
{
	if (FAILED(
		CGameObject::Initialize(pArg)))
	{
		return E_FAIL;
	}

	return S_OK;
}

void CAnimationObject::Update(_float fTimeDelta)
{
	CGameObject::Update(fTimeDelta);

}

void CAnimationObject::UpdateRenderVisibility(const BoundingBox& WorldBounds)
{


	const CCameraObject* MainCamera = CGameInstance::Get().GetActiveCamera();

	// 원본 경계 상자는 유지하고 카메라와 그림자 판정용 경계를 따로 만든다.
	BoundingBox MainViewBounds = WorldBounds;
	BoundingBox ShadowBounds = WorldBounds;

	const _float MaxExtent = std::max({
		WorldBounds.Extents.x,
		WorldBounds.Extents.y,
		WorldBounds.Extents.z
		});

	// 작은 객체는 최소 여유 범위를, 큰 객체는 크기에 비례한 여유 범위를 사용한다.
	const _float MainPadding =
		std::max(0.5f, MaxExtent * 0.1f);

	const _float ShadowPadding =
		std::max(1.f, MaxExtent * 0.25f);

	MainViewBounds.Extents.x += MainPadding;
	MainViewBounds.Extents.y += MainPadding;
	MainViewBounds.Extents.z += MainPadding;

	ShadowBounds.Extents.x += ShadowPadding;
	ShadowBounds.Extents.y += ShadowPadding;
	ShadowBounds.Extents.z += ShadowPadding;

	// 메인 카메라 절두체 판정
	m_bMainViewVisible =
		MainCamera == nullptr ||
		MainCamera->IntersectsViewVolume(MainViewBounds);

	// 그림자 캐스케이드 판정
	m_bShadowVisible = false;


	const CSM_DATA& CSM =
		CGameInstance::Get().Get_MainDirectionalLightData();

	if (!CSM.m_pLightHandle || !CSM.m_pShadowSRV)
	{
		RecordCullingResult(m_bMainViewVisible, m_bShadowVisible);
		return;
	}


	for(uint32_t i = 0; i < MAX_CASCADE_COUNT; ++i)
	{
		const _matrix CascadeViewProj = CGameInstance::Get().Get_CascadeShadowViewProj(i);

		if (IntersectsClipVolume(
			ShadowBounds,
			CascadeViewProj))
		{
			m_bShadowVisible = true;
			break;
		}
	}

	RecordCullingResult(m_bMainViewVisible, m_bShadowVisible);
}

void CAnimationObject::UpdateCullingDebugGUI()
{
	if (!ImGui::Begin("Animation Culling Debug"))
	{
		ImGui::End();
		return;
	}

	const auto& Stats = g_AnimationCullingStats;
	const _float fCullRatio = Stats.iTested > 0
		? static_cast<_float>(Stats.iFullyCulled) / static_cast<_float>(Stats.iTested)
		: 0.f;

	ImGui::Text("Frame : %llu", static_cast<unsigned long long>(Stats.iFrame));
	ImGui::Separator();
	ImGui::Text("Tested               : %u", Stats.iTested);
	ImGui::TextColored(ImVec4(0.25f, 1.f, 0.25f, 1.f), "Main Visible         : %u", Stats.iMainVisible);
	ImGui::TextColored(ImVec4(0.35f, 0.75f, 1.f, 1.f), "Shadow Visible       : %u", Stats.iShadowVisible);
	ImGui::Text("Main + Shadow         : %u", Stats.iMainAndShadowVisible);
	ImGui::TextColored(ImVec4(1.f, 0.8f, 0.2f, 1.f), "Shadow Only           : %u", Stats.iShadowOnlyVisible);
	ImGui::TextColored(ImVec4(1.f, 0.3f, 0.3f, 1.f), "Fully Culled          : %u", Stats.iFullyCulled);
	ImGui::Separator();
	ImGui::Text("Full Cull Ratio       : %.1f%%", fCullRatio * 100.f);
	ImGui::ProgressBar(fCullRatio, ImVec2(-FLT_MIN, 0.f));
	ImGui::Spacing();
	ImGui::TextDisabled("Main=false, Shadow=true: shadow pass only");
	ImGui::TextDisabled("Main=false, Shadow=false: no render submission");
	ImGui::End();
}

_bool CAnimationObject::IntersectsClipVolume(const BoundingBox& WorldBounds, _fmatrix ViewProj)
{
	_float4x4 VM{};
	XMStoreFloat4x4(&VM, ViewProj);

	_float4 Planes[6]{
		{
			// 왼쪽 평면

			VM._11 + VM._14,
			VM._21 + VM._24,
			VM._31 + VM._34,
			VM._41 + VM._44
		},


		{
			// 오른쪽 평면
			-VM._11 + VM._14,
			-VM._21 + VM._24,
			-VM._31 + VM._34,
			-VM._41 + VM._44
		},

		{
			// 위쪽 평면
			-VM._12 + VM._14,
			-VM._22 + VM._24,
			-VM._32 + VM._34,
			-VM._42 + VM._44
		},
		{
			// 아래쪽 평면
			VM._12 + VM._14,
			VM._22 + VM._24,
			VM._32 + VM._34,
			VM._42 + VM._44
		},
		{
			// 근평면
			VM._13,
			VM._23,
			VM._33,
			VM._43
		},
		{
			// 원평면
			-VM._13 + VM._14,
			-VM._23 + VM._24,
			-VM._33 + VM._34,
			-VM._43 + VM._44
		}

	};


	const _float3 Center = WorldBounds.Center;
	const _float3 Extent = WorldBounds.Extents; 

	for (_float4& Plane : Planes)
	{
		const _float Length = sqrtf(Plane.x * Plane.x + Plane.y * Plane.y + Plane.z * Plane.z);

		if(Length <= FLT_EPSILON)
			continue;

		Plane.x /= Length;
		Plane.y /= Length;
		Plane.z /= Length;
		Plane.w /= Length;

		// AABB를 평면 법선에 투영한 반지름

		const _float Radius = Extent.x * fabsf(Plane.x) + Extent.y * fabsf(Plane.y) + Extent.z * fabsf(Plane.z);
		const _float Distance =Center.x * Plane.x +Center.y * Plane.y +Center.z * Plane.z +Plane.w;

		// 박스 전체가 평면 바깥이면 클립 영역과 겹치지 않는다.
		if (Distance + Radius < 0.f)
			return false;
	}


	return true;
}
