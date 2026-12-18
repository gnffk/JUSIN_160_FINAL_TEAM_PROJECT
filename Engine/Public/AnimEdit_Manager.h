#pragma once

#include "Engine_Defines.h"
#include "ComAnimator.h"

NS_BEGIN(Engine)
class CGameObject;

class CAnimEdit_Manager final : public CEngineBase
{

public:
	struct SPEED_KEY
	{
		float fTime = 0.f;
		float fSpeed = 1.f;
	};
	struct BAKE_SAMPLE
	{
		float fSourceTrackPosition = 0.f; // 원본에서 읽을 시간
		float fBakedTrackPosition = 0.f;  // 새 애니메이션에 저장할 시간
	};

private:
	CAnimEdit_Manager();
	~CAnimEdit_Manager();

public:
	HRESULT Initialize();

	HRESULT SetupTestModel();

	void Update(_float fTimeDelta);

	void SetTestModelHandle(const CHandle& handle) { m_hTestModel = handle; }
	_bool IsEditingTarget(const CHandle& handle) const { return m_hTestModel == handle; }
	void ClearTarget() { m_hTestModel = {}; }

	_string	GetAnimName(uint32_t iIndex, CHandle Handle);
	int32_t GetAnimIndex(CHandle Handle);

	// 애니메이션 편집
	void IMGUI_TopBar_Animation(CGameObject* pSampleObj, CComAnimator* pComAnimator);
	void IMGUI_Select_AnimType();
	void IMGUI_Slider_Animation();
	void IMGUI_Select_Animation();

	void IMGUI_Speed_Animation();

	void IMGUI_File_Rename(const std::string& Path, const std::string& fileName, const std::string& newfileName);

	// 파일 및 베이크 유틸리티
	_bool RenameAnimFile_Overwrite(const std::string& oldFullPath, const std::string& newAnimName, std::string& outNewFullPath);
	_bool IsSamePath(const std::filesystem::path& a, const std::filesystem::path& b);
	_bool IsAlreadyLoadedAnim(const std::vector<SPtr<CResModelAnim>>& animations, const std::filesystem::path& loadPath);

	_bool WriteSaveBakedBinary(const std::string& _path, const std::string& _Name);
	std::vector<BAKE_SAMPLE> BuildBakeSamples(float fSourceDuration, float fTickPerSecond, float fSampleFPS);
	KEYFRAME SampleChannelKeyFrame(CResModelChanel* pChannel, float fTrackPosition);

	void UpdateGUI();

	float GetSpeedAtTime(float fTrackPos);

	static UPtr<CAnimEdit_Manager> Create();

private:
	void IMGUI_TopBar_Action(CGameObject* pSampleObj,CComAnimator* pComAnimator);

	void IMGUI_ActionEditor();
	_bool SaveActions(const CComAnimator& animator, const std::filesystem::path& path) const;
	_bool LoadActions(CComAnimator& animator, const std::filesystem::path& path);
	void RefreshActionLastTime(CComAnimator::ACTIONSTRUCT& action, CGameObject* pSampleObj) const;

	// 액션 편집
	int32_t m_iSelectedActionIndex = -1;
	std::filesystem::path m_ActionFilePath{ "./Resources/SampleClient/Actions/Actions.json" };
	std::string m_strActionStatus;

	// 미리보기 대상
	CHandle m_hTestModel{};
	_float m_fTimeDelta{ 0.f };
	uint32_t m_iCurrentAnimIndex{};

	// 파일 및 본 검색
	bool m_bFilePopupOpen = false;

	std::string m_strOriginalPath;
	std::string m_strNewPath;
	_char m_szAnimationSearch[256]{};
	_char m_szBoneSearch[128]{};
	int32_t m_iSelectedBoneIndex{ -1 };
	_bool m_bDrawSkeleton{ true };
	_float m_fMaxBoneLinkLength{ 0.6f };

	std::vector<SPEED_KEY> m_SpeedKeys;
};

NS_END
