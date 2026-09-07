#include "pch.h"
#include "Player_Attack_State.h"

#include "Player.h"
#include "Player_StateMachine.h"
#include "ComAnimator.h"
#include "ComCharacterMotor.h"
#include "ComCharacterMoveIntent.h"
#include "ComModelInstance.h"
#include "PlayerThirdPersonCamera.h"
#include "PlayerAnimationRatioGuard.h"
#include "ResModel.h"
#include "ResModelAnim.h"
#include "UIManager.h"

NS_USING(Client)


void CPlayer_Attack_State::Enter(CStateMachine* pStateMachine)
{
	auto* player = pStateMachine ? pStateMachine->GetOwner<CPlayer>() : nullptr;
	auto* playerStateMachine = Cast<CPlayer_StateMachine>(pStateMachine);
	if (!player || !playerStateMachine)
		return;



	CacheAnimationIndices(*player);

	m_iCurrentForwardLightAnimation = static_cast<size_t>(Engine::RandInt(0,(int32_t)(m_ForwardLightAnimations.size()) - 1));
	m_iComboCount = 1;
	m_bAttackQueued = false;
	m_bPlayingHeavy = false;
	m_bMagicBulletFired = false;
	m_fPreviousAnimationRatio = 0.f;

	auto* animator = player->GetAnimator();
	if (!animator)
	{
		playerStateMachine->RequestState(PLAYER_STATE::LOCOMOTION);
		return;
	}
	if (animator->HasUpperAnimation())
		animator->Stop_UpperAnim(0.08f);
	if (auto* pCamera = Engine::Cast<CPlayerThirdPersonCamera>(
		CGameInstance::Get().GetActiveCamera()); pCamera)
	{
		const _bool bDistanceOverride = pCamera->BeginDistanceOverride(
			ATTACK_CAMERA_DISTANCE_OFFSET,
			ATTACK_CAMERA_BLEND_IN_RESPONSE);
		const _bool bFovOverride = pCamera->BeginFovOverride(
			ATTACK_CAMERA_FOV_Y,
			ATTACK_CAMERA_BLEND_IN_RESPONSE);
		const _bool bHeightOverride = pCamera->BeginHeightOverride(
			ATTACK_CAMERA_HEIGHT_OFFSET,
			ATTACK_CAMERA_BLEND_IN_RESPONSE);
		if (bDistanceOverride || bFovOverride || bHeightOverride)
			m_hDistanceOverrideCamera = pCamera->GetHandle();
	}
	CGameInstance::Get().Set_RadialBlurIntensity(0.f);

	player->SetCurrentMoveSpeed(0.f);
	player->SetMovementLocked(true);
	player->SetRootMotionTranslationActive(true);
	player->SetRootMotionRotationActive(false);
	if (auto* moveIntent = player->GetMoveIntent())
	{
		moveIntent->ClearMoveIntent();
		moveIntent->ClearFacingIntent();
	}

	if (!PlayDirectionalAttack(*player, false))
		playerStateMachine->RequestState(PLAYER_STATE::LOCOMOTION);

	pTarget = CGameInstance::Get().GetGameObjectByHandle(player->GetTargetHandle());
	
	player->SetCurrentSkill(PLAYER_SKILL_TYPE::ATTACK);
}

void CPlayer_Attack_State::Exit(CStateMachine* pStateMachine)
{
	auto* player = pStateMachine ? pStateMachine->GetOwner<CPlayer>() : nullptr;
	if (!player)
		return;
	if (m_hDistanceOverrideCamera)
	{
		if (auto* pCamera = CGameInstance::Get().GetGameObjectByHandleT<
			CPlayerThirdPersonCamera>(*m_hDistanceOverrideCamera))
		{
			pCamera->EndDistanceOverride(
				ATTACK_CAMERA_BLEND_OUT_RESPONSE);
			pCamera->EndFovOverride(
				ATTACK_CAMERA_BLEND_OUT_RESPONSE);
			pCamera->EndHeightOverride(
				ATTACK_CAMERA_BLEND_OUT_RESPONSE);
		}
		m_hDistanceOverrideCamera.reset();
	}
	CGameInstance::Get().Set_RadialBlurIntensity(0.f);

	player->SetMovementLocked(false);
	player->SetRootMotionTranslationActive(false);
	player->SetRootMotionRotationActive(false);
	m_iComboCount = 0;
	m_bAttackQueued = false;
	m_bPlayingHeavy = false;
	m_bMagicBulletFired = false;
	m_fPreviousAnimationRatio = 0.f;
}

void CPlayer_Attack_State::Update(CStateMachine* pStateMachine, _float fTimeDelta)
{
	auto* player = pStateMachine ? pStateMachine->GetOwner<CPlayer>() : nullptr;
	auto* playerStateMachine = Cast<CPlayer_StateMachine>(pStateMachine);
	if (!player || !playerStateMachine)
		return;

	auto* animator = player->GetAnimator();
	if (!animator)
	{
		playerStateMachine->RequestState(PLAYER_STATE::LOCOMOTION);
		return;
	}

	




	const _float fPreviousAnimationRatio = m_fPreviousAnimationRatio;
	const _float fAnimationRatio =
		PlayerAnimationRatioGuard::Sanitize(
			animator->GetPlayAnimRatio());

	// 시전 초반에 부드럽게 선명해졌다가 타격 이후 빠르게 복원한다.
	// SmoothStep 곡선을 사용해 프레임 경계에서 블러가 튀지 않게 한다.
	_float fBlurRatio{};
	if (fAnimationRatio < ATTACK_BLUR_FADE_IN_END_RATIO)
	{
		const _float t = std::clamp(
			fAnimationRatio / ATTACK_BLUR_FADE_IN_END_RATIO, 0.f, 1.f);
		fBlurRatio = t * t * (3.f - 2.f * t);
	}
	else if (fAnimationRatio < ATTACK_BLUR_FADE_OUT_END_RATIO)
	{
		const _float t = std::clamp(
			(fAnimationRatio - ATTACK_BLUR_FADE_IN_END_RATIO) /
			(ATTACK_BLUR_FADE_OUT_END_RATIO - ATTACK_BLUR_FADE_IN_END_RATIO),
			0.f, 1.f);
		fBlurRatio = 1.f - t * t * (3.f - 2.f * t);
	}
	CGameInstance::Get().Set_RadialBlurIntensity(
		ATTACK_RADIAL_BLUR_INTENSITY * fBlurRatio);

	const _float fMagicBulletFireRatio =
		m_bPlayingHeavy
		? HEAVY_MAGIC_BULLET_FIRE_RATIO
		: LIGHT_MAGIC_BULLET_FIRE_RATIO;

	if (!m_bMagicBulletFired &&
		fPreviousAnimationRatio < fMagicBulletFireRatio &&
		fAnimationRatio >= fMagicBulletFireRatio)
	{
		player->Attack_Magic_Bullet();
		m_bMagicBulletFired = true;
	}


	if (fAnimationRatio >= MOVE_CANCEL_START_RATIO &&player->HasRawMoveInput()) {
		m_bAttackQueued = false;
		playerStateMachine->RequestState(PLAYER_STATE::LOCOMOTION);
		return;
	}


	const _bool bInComboInputWindow =
		PlayerAnimationRatioGuard::Intersects(
			fPreviousAnimationRatio,
			fAnimationRatio,
			COMBO_INPUT_START_RATIO,
			COMBO_INPUT_END_RATIO);

	const _bool bPointerCapturedByUI =
		ImGui::GetIO().WantCaptureMouse ||
		GET_SINGLE(UIManager)->IsPointerOverInteractiveUI();

	if (bInComboInputWindow &&
		!bPointerCapturedByUI &&
		CGameInstance::Get().MouseDown(MOUSEKEYSTATE::LB))
	{
		m_bAttackQueued = true;
	}

	m_fPreviousAnimationRatio = fAnimationRatio;
	 
	if (m_bAttackQueued && fAnimationRatio >= COMBO_LINK_RATIO)
	{
		m_bAttackQueued = false;
		++m_iComboCount;

		if (m_iComboCount == 3)
		{
			m_iComboCount = 0;
			if (!PlayDirectionalAttack(*player, true))
				playerStateMachine->RequestState(PLAYER_STATE::LOCOMOTION);
			return;
		}

		m_iCurrentForwardLightAnimation =
			(m_iCurrentForwardLightAnimation + 1) %
			m_ForwardLightAnimations.size();

		if (!PlayDirectionalAttack(*player, false))
			playerStateMachine->RequestState(PLAYER_STATE::LOCOMOTION);
		return;
	}

	if (animator->GetFinish())
		playerStateMachine->RequestState(PLAYER_STATE::LOCOMOTION);
}

_bool CPlayer_Attack_State::PlayParryCounterAttack(
	CPlayer& player, const _float3& vAttackPosition)
{
	auto* pAnimator = player.GetAnimator();
	if (!pAnimator)
		return false;

	_vector vLook = XMVectorSetY(player.GetTransform().GetState(STATE::LOOK), 0.f);
	_vector vRight = XMVectorSetY(player.GetTransform().GetState(STATE::RIGHT), 0.f);
	const _vector vPlayerPosition = player.GetTransform().GetState(STATE::POSITION);
	_vector vDirection{};
	if (auto* pCurrentTarget = CGameInstance::Get().GetGameObjectByHandle(
		player.GetTargetHandle());
		pCurrentTarget && !pCurrentTarget->GetPendingDestroy())
	{
		// 반격을 누르는 순간의 실제 타깃 방향을 우선한다.
		vDirection = XMVectorSetY(
			pCurrentTarget->GetTransform().GetState(STATE::POSITION) - vPlayerPosition, 0.f);
	}
	else
	{
		// 타깃이 사라진 경우에만 패링 당시 공격 위치를 사용한다.
		vDirection = XMVectorSetY(XMLoadFloat3(&vAttackPosition) - vPlayerPosition, 0.f);
	}
	if (XMVectorGetX(XMVector3LengthSq(vDirection)) <= FLT_EPSILON)
		vDirection = vLook;

	vLook = XMVector3Normalize(vLook);
	vRight = XMVector3Normalize(vRight);
	vDirection = XMVector3Normalize(vDirection);
	const _float fAngle = XMConvertToDegrees(std::atan2(
		XMVectorGetX(XMVector3Dot(vRight, vDirection)),
		XMVectorGetX(XMVector3Dot(vLook, vDirection))));
	const _float fAbsAngle = std::abs(fAngle);

	size_t iDirection = 0;
	if (fAbsAngle >= 135.f)
		iDirection = fAngle < 0.f ? 3 : 4;
	else if (fAbsAngle >= 45.f)
		iDirection = fAngle < 0.f ? 1 : 2;

	const int32_t iAnimation = m_ParryCounterAnimations[iDirection];
	if (iAnimation < 0)
		return false;

	m_bPlayingParryCounter = true;
	m_bParryCounterSpeedRestored = false;
	m_bPlayingHeavy = true;
	m_bMagicBulletFired = false;
	m_fPreviousAnimationRatio = 0.f;
	player.SetRootMotionTranslationActive(true);
	player.SetRootMotionRotationActive(true);
	pAnimator->Play_Anim(iAnimation, false, ATTACK_BLEND_DURATION);
	pAnimator->GetCurAnimState().fSpeed = PARRY_COUNTER_ANIMATION_SPEED;
	return true;
}

CPlayer_Attack_State::ATTACK_DIRECTION
CPlayer_Attack_State::ResolveAttackDirection(const CPlayer& player) const
{
	auto* camera =
		CGameInstance::Get().GetActiveCamera("PlayerCamera");

	if (!camera)
		return ATTACK_DIRECTION::FWD;

	_vector vPlayerLook =
		XMVectorSetY(player.GetTransform().GetState(STATE::LOOK), 0.f);
	_vector vPlayerRight =
		XMVectorSetY(player.GetTransform().GetState(STATE::RIGHT), 0.f);

	_vector vAttackDirection =
		XMVectorSetY(camera->GetTransform().GetState(STATE::LOOK), 0.f);

	auto* pTarget = CGameInstance::Get().GetGameObjectByHandle(
		player.GetTargetHandle());

	if (pTarget && !pTarget->GetPendingDestroy())
	{
		const _vector vPlayerPosition =
			player.GetTransform().GetState(STATE::POSITION);

		const _vector vTargetPosition =
			pTarget->GetTransform().GetState(STATE::POSITION);

		vAttackDirection =
			XMVectorSetY(vTargetPosition - vPlayerPosition, 0.f);
	}
	
	else
	{
		// 타겟이 없거나 제거됐으면 카메라 방향
		vAttackDirection = XMVectorSetY(camera->GetTransform().GetState(STATE::LOOK),0.f);
	}

	constexpr _float EPSILON =std::numeric_limits<_float>::epsilon();
	if (XMVectorGetX(XMVector3LengthSq(vPlayerLook)) <= EPSILON ||
		XMVectorGetX(XMVector3LengthSq(vPlayerRight)) <= EPSILON ||
		XMVectorGetX(XMVector3LengthSq(vAttackDirection)) <= EPSILON)
	{
		return ATTACK_DIRECTION::FWD;
	}

	vPlayerLook = XMVector3Normalize(vPlayerLook);
	vPlayerRight = XMVector3Normalize(vPlayerRight);
	vAttackDirection = XMVector3Normalize(vAttackDirection);

	const _float fForward = XMVectorGetX(XMVector3Dot(vPlayerLook, vAttackDirection));
	const _float fRight = XMVectorGetX(XMVector3Dot(vPlayerRight, vAttackDirection));
	const _float fSignedAngle = XMConvertToDegrees(std::atan2(fRight, fForward));
	const _float fAbsAngle = std::abs(fSignedAngle);
	const _bool bRight = fSignedAngle >= 0.f;

	if (fAbsAngle < 22.5f)
		return ATTACK_DIRECTION::FWD;
	if (fAbsAngle < 67.5f)
		return bRight
			? ATTACK_DIRECTION::RHT_45
			: ATTACK_DIRECTION::LFT_45;
	if (fAbsAngle < 112.5f)
		return bRight
			? ATTACK_DIRECTION::RHT_90
			: ATTACK_DIRECTION::LFT_90;
	if (fAbsAngle < 157.5f)
		return bRight
			? ATTACK_DIRECTION::RHT_135
			: ATTACK_DIRECTION::LFT_135;

	return bRight
		? ATTACK_DIRECTION::RHT_180
		: ATTACK_DIRECTION::LFT_180;
}

int32_t CPlayer_Attack_State::GetAttackAnimation(ATTACK_DIRECTION eDirection,_bool bHeavy) const
{
	if (eDirection == ATTACK_DIRECTION::FWD)
	{
		if (bHeavy)
			return m_ForwardHvyAnimations.front();

		return m_ForwardLightAnimations[
			m_iCurrentForwardLightAnimation];
	}

	const size_t iDirection = (size_t)(eDirection);
	if (iDirection >= ATTACK_DIRECTION_COUNT)
		return -1;

	return bHeavy
		? m_DirectionalHeavyAnimations[iDirection]
		: m_DirectionalLightAnimations[iDirection];
}

_bool CPlayer_Attack_State::PlayDirectionalAttack(CPlayer& player,_bool bHeavy)
{
	auto* animator = player.GetAnimator();
	if (!animator)
		return false;

	ATTACK_DIRECTION eDirection = ResolveAttackDirection(player);
	int32_t iAnimation = GetAttackAnimation(eDirection, bHeavy);

	if (iAnimation < 0)
	{
		eDirection = ATTACK_DIRECTION::FWD;
		iAnimation = bHeavy ? m_ForwardHvyAnimations.front() : m_ForwardLightAnimations[m_iCurrentForwardLightAnimation];
	}

	if (iAnimation < 0)
		return false;

	m_bPlayingHeavy = bHeavy;
	m_bMagicBulletFired = false;
	m_fPreviousAnimationRatio = 0.f;
	// 왼쪽 90도 회전 클립은 루트 모션 방향을 별도로 보정한다.
	player.SetRootMotionTranslationActive(eDirection != ATTACK_DIRECTION::LFT_90);
	player.SetRootMotionRotationActive(bHeavy || eDirection != ATTACK_DIRECTION::FWD);
	animator->Play_Anim(iAnimation,false,ATTACK_BLEND_DURATION);
	animator->GetCurAnimState().fSpeed = 1.3f;
	return true;
}

void CPlayer_Attack_State::CacheAnimationIndices(const CPlayer& player)
{
	if (m_bAnimationIndicesCached)
		return;

	m_ForwardLightAnimations[0] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Lht_01_anm.bin");
	m_ForwardLightAnimations[1] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Lht_02_anm.bin");
	m_ForwardLightAnimations[2] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Lht_03_Uppercut_anm.bin");
	m_ForwardLightAnimations[3] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Lht_04_anm.bin");
	m_ForwardLightAnimations[4] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Lht_05_anm.bin");
	m_ForwardLightAnimations[5] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Lht_06_anm.bin");
	m_ForwardLightAnimations[6] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Lht_07_anm.bin");
	m_ForwardLightAnimations[7] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Lht_08_anm.bin");
	m_ForwardLightAnimations[8] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Lht_09_anm.bin");
	m_ForwardLightAnimations[9] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Lht_StepBwd_01_anm.bin");
	m_ForwardLightAnimations[10] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Lht_StepBwd_02_anm.bin");
	m_ForwardLightAnimations[11] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Lht_StepBwd_03_anm.bin");
	m_ForwardLightAnimations[12] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Lht_StepBwd_04_anm.bin");

	m_ForwardHvyAnimations[0] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Hvy_01_Spin_anm.bin");
	m_ForwardHvyAnimations[1] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Hvy_02_anm.bin");
	m_ForwardHvyAnimations[2] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Hvy_03_anm.bin");
	m_ForwardHvyAnimations[3] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Hvy_04_anm.bin");
	m_ForwardHvyAnimations[4] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Hvy_05_anm.bin");
	m_ForwardHvyAnimations[5] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Hvy_06_anm.bin");
	m_ForwardHvyAnimations[6] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Hvy_08_anm.bin");
	m_ForwardHvyAnimations[7] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Hvy_09_anm.bin");
	m_ForwardHvyAnimations[8] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Hvy_frmLft_anm.bin");
	m_ForwardHvyAnimations[9] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Fwd_Hvy_frmRht_anm.bin");

	m_DirectionalLightAnimations.fill(-1);
	m_DirectionalHeavyAnimations.fill(-1);

	m_DirectionalLightAnimations[static_cast<size_t>(ATTACK_DIRECTION::FWD)] =m_ForwardLightAnimations.front();
	m_DirectionalLightAnimations[static_cast<size_t>(ATTACK_DIRECTION::LFT_45)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Lft_45_Lht_anm.bin");
	m_DirectionalLightAnimations[static_cast<size_t>(ATTACK_DIRECTION::LFT_90)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Lft_90_Lht_anm.bin");
	m_DirectionalLightAnimations[static_cast<size_t>(ATTACK_DIRECTION::LFT_135)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Lft_135_Lht_anm.bin");
	m_DirectionalLightAnimations[static_cast<size_t>(ATTACK_DIRECTION::LFT_180)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Lft_180_Lht_Spin_anm.bin");
	m_DirectionalLightAnimations[static_cast<size_t>(ATTACK_DIRECTION::RHT_45)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Rht_45_Lht_anm.bin");
	m_DirectionalLightAnimations[static_cast<size_t>(ATTACK_DIRECTION::RHT_90)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Rht_90_Lht_anm.bin");
	m_DirectionalLightAnimations[static_cast<size_t>(ATTACK_DIRECTION::RHT_135)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Rht_135_Lht_frmLft_anm.bin");
	m_DirectionalLightAnimations[static_cast<size_t>(ATTACK_DIRECTION::RHT_180)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Rht_180_Lht_Spin_anm.bin");

	m_DirectionalHeavyAnimations[static_cast<size_t>(ATTACK_DIRECTION::FWD)] = m_ForwardHvyAnimations.front();
	m_DirectionalHeavyAnimations[static_cast<size_t>(ATTACK_DIRECTION::LFT_45)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Lft_45_Hvy_anm.bin");
	m_DirectionalHeavyAnimations[static_cast<size_t>(ATTACK_DIRECTION::LFT_90)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Lft_90_Hvy_anm.bin");
	m_DirectionalHeavyAnimations[static_cast<size_t>(ATTACK_DIRECTION::LFT_135)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Lft_135_Hvy_anm.bin");
	m_DirectionalHeavyAnimations[static_cast<size_t>(ATTACK_DIRECTION::LFT_180)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Lft_180_Hvy_SpinRht_anm.bin");
	m_DirectionalHeavyAnimations[static_cast<size_t>(ATTACK_DIRECTION::RHT_45)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Rht_45_Hvy_anm.bin");
	m_DirectionalHeavyAnimations[static_cast<size_t>(ATTACK_DIRECTION::RHT_90)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Rht_90_Hvy_anm.bin");
	m_DirectionalHeavyAnimations[static_cast<size_t>(ATTACK_DIRECTION::RHT_135)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Rht_135_Hvy_anm.bin");
	m_DirectionalHeavyAnimations[static_cast<size_t>(ATTACK_DIRECTION::RHT_180)] = FindAnimationIndex(player, "AN_ProfessorSharp_MasterRig_Hu_Cmbt_Atk_Cast_Rht_180_Hvy_Spin_anm.bin");

	m_bAnimationIndicesCached = true;
}

int32_t CPlayer_Attack_State::FindAnimationIndex(const CPlayer& player,_string_view sAnimationName) const
{
	auto* modelInstance = player.GetModelInstance();
	if (!modelInstance || !modelInstance->GetModel())
		return -1;

	const auto& animations = modelInstance->GetModel()->GetAnimations();
	for (size_t i = 0; i < animations.size(); ++i)
	{
		if (animations[i] && animations[i]->GetAnimName() == sAnimationName)
			return static_cast<int32_t>(i);
	}

	return -1;
}


SPtr<CPlayer_Attack_State> CPlayer_Attack_State::Create()
{
	return ToSPtr(new CPlayer_Attack_State{});
}
