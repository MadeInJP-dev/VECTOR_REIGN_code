#include "AttachmentPointList.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/EditorField/EditorField.h"

#include "Application/Object/ObjectPicker.h"
#include "Application/Object/UI/Widget/UIButton/UIButton.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentPoint.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentInformations/AttachmentList.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentInformations/PerformanceView.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Common/GarageDecoration.h"

//==========================================================================================
// AttachmentPointList
//
// 部品は子から型(Core::TypeInfo::Cast)で集める。エディターで子を足したり消したりできるので、
// ポインタは毎フレーム集め直し、保存はしない(親子のつながりはオブジェクトマネージャーが保存する)。
// 箱のボタンのコールバックの中では ObjectContext を持てないので、選ぶ項目を予約して次の Tick で切り替える
//==========================================================================================
namespace App::Object::Garage
{
	namespace
	{
		// 箱の光り
		constexpr const char* DECO_BOX_BG = "Bg";		// 光らせる飾り(箱の下地)
		constexpr float BOX_FLASH_DURATION = 0.6f;		// 光が引くまで(秒)
		constexpr float BOX_FLASH_PEAK_ALPHA = 0.85f;	// 光った瞬間の下地の濃さ
	}

	//======================================================================================
	// 更新
	//======================================================================================
	void AttachmentPointList::Tick(Engine::GameObject::ObjectContext& a_context, PlayerSpawner* a_pSpawner)
	{
		CollectChildren();

		// 選んでいた項目が消えた(エディターで消した) : 全体へ戻す
		if (m_pSelectedPoint && std::find(m_pAttachmentPoints.begin(), m_pAttachmentPoints.end(), m_pSelectedPoint) == m_pAttachmentPoints.end())
		{
			m_pSelectedPoint = nullptr;
			if (m_pAttachmentList) m_pAttachmentList->Close(a_context, a_pSpawner);
			ApplyVisible(a_context);
		}

		TryBindButtons(a_context);

		// 開くのは全体から(一覧の入れ物を隠す)
		if (!m_isStarted)
		{
			m_isStarted = true;
			if (m_pAttachmentList) m_pAttachmentList->Close(a_context, nullptr);
			ApplyVisible(a_context);
		}

		if (m_hasSelectRequest)
		{
			m_hasSelectRequest = false;
			Select(a_context, a_pSpawner, FindPoint(m_requestedPointGUID));
		}

		// 一覧 : ホバーで付け替え、押されたら装備して全体へ戻る(戻るのは次のフレームの頭)。
		// 戻った先でどの箱が変わったか分かるよう、箱を光らせる
		if (m_pAttachmentList && m_pAttachmentList->Tick(a_context, a_pSpawner))
		{
			m_isBoxDirty = true;
			StartBoxFlash(a_context, m_pSelectedPoint);
			ReserveSelect({});
		}
		UpdateBoxFlash(a_context);

		// 性能の板 : ホバー中のアイテム(無ければ装備中のもの)
		if (m_pPerformanceView)
		{
			m_pPerformanceView->Show(a_context, m_pSelectedPoint, m_pAttachmentList ? m_pAttachmentList->GetHoverItem() : nullptr);
		}

		// 箱 : 今付いている武器(出撃構成から引き直す)
		if (m_isBoxDirty)
		{
			for (AttachmentPoint* _pPoint : m_pAttachmentPoints)
			{
				_pPoint->RefreshCurrent(a_context);
				_pPoint->RefreshBox(a_context);
			}
			m_isBoxDirty = false;
		}
	}

	void AttachmentPointList::ReserveSelect(const Core::GUID& a_pointGUID)
	{
		m_hasSelectRequest = true;
		m_requestedPointGUID = a_pointGUID;
	}

	//======================================================================================
	// 子から部品を集める
	//======================================================================================
	void AttachmentPointList::CollectChildren()
	{
		m_pAttachmentPoints.clear();
		m_pAttachmentList = nullptr;
		m_pPerformanceView = nullptr;

		if (!RefObjectManager()) return;

		for (const Engine::GameObject::ObjectHandle& _childHandle : GetChildHandles())
		{
			Engine::GameObject::BaseObject* _pChild = RefObjectManager()->RefObject(_childHandle);

			if (auto* _pPoint = Core::TypeInfo::Cast<AttachmentPoint>(_pChild))
			{
				m_pAttachmentPoints.push_back(_pPoint);
			}
			else if (auto* _pList = Core::TypeInfo::Cast<AttachmentList>(_pChild))
			{
				if (!m_pAttachmentList) m_pAttachmentList = _pList;
			}
			else if (auto* _pView = Core::TypeInfo::Cast<PerformanceView>(_pChild))
			{
				if (!m_pPerformanceView) m_pPerformanceView = _pView;
			}
		}

		// 項目が変わったら箱へ差し込み直す
		if (m_boundPointGUIDVec.size() != m_pAttachmentPoints.size())
		{
			m_isBound = false;
		}
		else
		{
			for (size_t _i = 0; _i < m_pAttachmentPoints.size(); ++_i)
			{
				if (m_boundPointGUIDVec[_i] != m_pAttachmentPoints[_i]->GetGUID()) { m_isBound = false; break; }
			}
		}
	}

	AttachmentPoint* AttachmentPointList::FindPoint(const Core::GUID& a_guid) const
	{
		if (!a_guid.IsValid()) return nullptr;
		for (AttachmentPoint* _pPoint : m_pAttachmentPoints)
		{
			if (_pPoint->GetGUID() == a_guid) return _pPoint;
		}
		return nullptr;
	}

	//======================================================================================
	// 箱のボタンへ差し込む
	//--------------------------------------------------------------------------------------
	// 項目は GUID で覚えさせる(項目を消しても、消えたものを指したままにならないように)
	//======================================================================================
	void AttachmentPointList::TryBindButtons(Engine::GameObject::ObjectContext& a_context)
	{
		if (m_isBound) return;

		auto* _pObjectManager = a_context.pObjectManager;
		if (!_pObjectManager) return;

		m_boundPointGUIDVec.clear();
		for (AttachmentPoint* _pPoint : m_pAttachmentPoints)
		{
			const Core::GUID _pointGUID = _pPoint->GetGUID();
			m_boundPointGUIDVec.push_back(_pointGUID);

			Picker::CheckFound<UIButton>(_pObjectManager, _pPoint->GetBoxButtonGUID(), "AttachmentPointList", "BoxButton");
			if (auto* _pBox = Picker::Find<UIButton>(_pObjectManager, _pPoint->GetBoxButtonGUID()))
			{
				_pBox->SetOnClick([this, _pointGUID]() { ReserveSelect(_pointGUID); });
			}
		}

		m_isBound = true;
		m_isBoxDirty = true;
	}

	//======================================================================================
	// 選ぶ項目を切り替える
	//======================================================================================
	void AttachmentPointList::Select(Engine::GameObject::ObjectContext& a_context, PlayerSpawner* a_pSpawner, AttachmentPoint* a_pPoint)
	{
		if (a_pPoint == m_pSelectedPoint) return;

		// 前の項目の一覧を閉じる(ホバーで付け替えていた武器を戻す)
		if (m_pAttachmentList) m_pAttachmentList->Close(a_context, a_pSpawner);

		m_pSelectedPoint = a_pPoint;
		if (m_pSelectedPoint && m_pAttachmentList) m_pAttachmentList->Open(a_context, *m_pSelectedPoint);

		ApplyVisible(a_context);
	}

	void AttachmentPointList::ApplyVisible(Engine::GameObject::ObjectContext& a_context)
	{
		if (auto* _pPanel = Picker::Find<Engine::GameObject::BaseObject>(a_context.pObjectManager, m_overviewPanelGUID))
		{
			_pPanel->SetVisible(!IsZoom());
		}
	}

	//======================================================================================
	// 箱の光り
	//--------------------------------------------------------------------------------------
	// 下地の濃さを一度強くしてから、元の濃さへなだらかに戻す。
	// 光っている途中で別の箱を光らせるときは、前の箱を元の濃さへ戻してから
	//======================================================================================
	void AttachmentPointList::StartBoxFlash(Engine::GameObject::ObjectContext& a_context, const AttachmentPoint* a_pPoint)
	{
		if (!a_pPoint) return;

		if (m_flashBoxGUID.IsValid())
		{
			SetDecorationAlpha(a_context, m_flashBoxGUID, DECO_BOX_BG, m_flashBaseAlpha);
		}

		m_flashBoxGUID = a_pPoint->GetBoxButtonGUID();
		m_flashBaseAlpha = GetDecorationAlpha(a_context, m_flashBoxGUID, DECO_BOX_BG, 0.0f);
		m_flashTime = 0.0f;
	}

	void AttachmentPointList::UpdateBoxFlash(Engine::GameObject::ObjectContext& a_context)
	{
		if (!m_flashBoxGUID.IsValid()) return;

		m_flashTime += a_context.dt;
		if (m_flashTime >= BOX_FLASH_DURATION)
		{
			SetDecorationAlpha(a_context, m_flashBoxGUID, DECO_BOX_BG, m_flashBaseAlpha);
			m_flashBoxGUID = {};
			return;
		}

		// 初めに強く、だんだん引く
		const float _remain = 1.0f - m_flashTime / BOX_FLASH_DURATION;
		const float _peak = std::max(BOX_FLASH_PEAK_ALPHA, m_flashBaseAlpha);
		SetDecorationAlpha(a_context, m_flashBoxGUID, DECO_BOX_BG, m_flashBaseAlpha + (_peak - m_flashBaseAlpha) * _remain * _remain);
	}

	//======================================================================================
	// シリアライズ
	//======================================================================================
	void AttachmentPointList::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& /*a_context*/)
	{
		a_ar.GUIDField("OverviewPanelGUID", m_overviewPanelGUID);

		if (a_ar.IsLoading())
		{
			// 指し先が変わったので差し込み直す。開くのは全体から
			m_isBound = false;
			m_isStarted = false;
			m_isBoxDirty = true;
			m_pSelectedPoint = nullptr;
			m_hasSelectRequest = false;
			m_boundPointGUIDVec.clear();
			m_flashBoxGUID = {};
		}
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	void AttachmentPointList::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		CollectChildren();

		Engine::EditorField::Header("State");
		Engine::EditorField::Value("Selected", "%s", m_pSelectedPoint ? m_pSelectedPoint->GetMountLabel() : "Overview");
		for (size_t _i = 0; _i < m_pAttachmentPoints.size(); ++_i)
		{
			Engine::EditorField::IDScope _id(static_cast<int>(_i));
			if (Engine::EditorField::SmallButton(m_pAttachmentPoints[_i]->GetMountLabel())) ReserveSelect(m_pAttachmentPoints[_i]->GetGUID());
			Engine::EditorField::SameLine();
		}
		if (Engine::EditorField::SmallButton("Overview")) ReserveSelect({});
		Engine::EditorField::Tooltip("構図を見るときはここで切り替える(保存はされない)");

		Engine::EditorField::Header("UI");
		Picker::DrawCombo<Engine::GameObject::BaseObject>("OverviewPanel", a_context.pObjectManager, m_overviewPanelGUID);
		Engine::EditorField::Tooltip("全体で出すもの(箱)をまとめた入れ物。項目を選んでいる間は隠す");

		Engine::EditorField::Header("Children");
		Engine::EditorField::Value("AttachmentPoint", "%zu", m_pAttachmentPoints.size());
		Engine::EditorField::Value("AttachmentList", "%s", m_pAttachmentList ? "found" : "none");
		Engine::EditorField::Value("PerformanceView", "%s", m_pPerformanceView ? "found" : "none");
		if (!m_pAttachmentList || !m_pPerformanceView)
		{
			Engine::EditorField::WarningText("AttachmentList と PerformanceView を子に1つずつ置くこと");
		}
	}
}
