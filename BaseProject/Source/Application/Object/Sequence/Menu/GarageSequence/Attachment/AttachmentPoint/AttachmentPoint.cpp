#include "AttachmentPoint.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/ECS/World/World.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/EditorField/EditorField.h"

#include "Application/Object/ObjectPicker.h"
#include "Application/Object/UI/Widget/UIButton/UIButton.h"
#include "Application/Object/Sequence/Menu/GarageSequence/GarageSequence.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPointList.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentItem/HandWeapon/HandWeaponItem.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentItem/ShoulderWeapon/ShoulderWeaponItem.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Common/GarageDecoration.h"

#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Camera/FocusParamComponent.h"
#include "Application/WorldResource/GameDataResource.h"

//==========================================================================================
// AttachmentPoint
//
// 取り付け口1つぶんの、選べるアタッチメントと今付いているもの、寄ったときのカメラの目標値。
// 機体の武器の付け替え(PlayerSpawner)は一覧(AttachmentList)がする。ここは出撃構成を読み書きするだけ
//==========================================================================================
namespace App::Object::Garage
{
	namespace
	{
		// 箱の飾りの名前
		constexpr const char* DECO_SLOT = "Slot";	// 取り付け口の名前
		constexpr const char* DECO_NAME = "Name";	// 武器の名前
		constexpr const char* DECO_ICON = "Icon";	// 武器の絵

		/// <summary>
		/// 出撃構成の取り付け口の武器を指す
		/// </summary>
		/// <param name="a_loadout">出撃構成</param>
		/// <param name="a_mount">取り付け口</param>
		/// <returns>武器のプレハブの GUID の置き場所。取り付け口が範囲外なら nullptr</returns>
		Core::GUID* RefLoadoutWeapon(Game::PlayerLoadout& a_loadout, Component::EWeaponMount a_mount)
		{
			switch (a_mount)
			{
			case Component::EWeaponMount::RightHand:		return &a_loadout.rightHandWeaponPrefabGUID;
			case Component::EWeaponMount::LeftHand:			return &a_loadout.leftHandWeaponPrefabGUID;
			case Component::EWeaponMount::RightShoulder:	return &a_loadout.shoulderWeaponPrefabGUID;
			case Component::EWeaponMount::LeftShoulder:		return &a_loadout.leftShoulderWeaponPrefabGUID;
			default:										return nullptr;
			}
		}
	}

	//======================================================================================
	// 開始 : アイテムのプレハブを読み、性能を引く
	//======================================================================================
	void AttachmentPoint::Start(Engine::GameObject::ObjectContext& a_context)
	{
		ReloadItems(a_context);
	}

	//======================================================================================
	// アイテム
	//======================================================================================
	const AttachmentItemBase* AttachmentPoint::GetItem(size_t a_index) const
	{
		return (a_index < m_upAttachmentItems.size()) ? m_upAttachmentItems[a_index].get() : nullptr;
	}

	std::unique_ptr<AttachmentItemBase> AttachmentPoint::CreateItem() const
	{
		if (IsShoulder()) return std::make_unique<ShoulderWeaponItem>();
		return std::make_unique<HandWeaponItem>();
	}

	void AttachmentPoint::RebuildItemKind()
	{
		for (auto& _upItem : m_upAttachmentItems)
		{
			auto _upNew = CreateItem();
			_upNew->SetEntry(_upItem->GetEntry());
			_upItem = std::move(_upNew);
		}
		m_pCurrentItem = nullptr;
		++m_itemRevision;
	}

	void AttachmentPoint::ReloadItems(Engine::GameObject::ObjectContext& a_context)
	{
		for (auto& _upItem : m_upAttachmentItems)
		{
			_upItem->Load(a_context);
		}
		RefreshCurrent(a_context);
	}

	//======================================================================================
	// 今付いているもの : 出撃構成から引く
	//======================================================================================
	void AttachmentPoint::RefreshCurrent(Engine::GameObject::ObjectContext& a_context)
	{
		m_pCurrentItem = nullptr;
		m_currentWeaponGUID = {};

		Game::GlobalGameContext* _pGameData = WorldResource::GameDataResource::Find(a_context.pWorld);
		if (!_pGameData) return;

		const Core::GUID* _pWeapon = RefLoadoutWeapon(_pGameData->loadout, m_mount);
		if (!_pWeapon) return;

		m_currentWeaponGUID = *_pWeapon;
		if (!m_currentWeaponGUID.IsValid()) return;

		for (const auto& _upItem : m_upAttachmentItems)
		{
			if (_upItem->GetEntry().prefabGUID == m_currentWeaponGUID)
			{
				m_pCurrentItem = _upItem.get();
				break;
			}
		}
	}

	bool AttachmentPoint::Equip(Engine::GameObject::ObjectContext& a_context, size_t a_index)
	{
		const AttachmentItemBase* _pItem = GetItem(a_index);
		if (!_pItem) return false;

		Game::GlobalGameContext* _pGameData = WorldResource::GameDataResource::Find(a_context.pWorld);
		if (!_pGameData) return false;

		Core::GUID* _pWeapon = RefLoadoutWeapon(_pGameData->loadout, m_mount);
		if (!_pWeapon) return false;

		// 同じ武器なら変えない
		if (*_pWeapon == _pItem->GetEntry().prefabGUID) return false;

		*_pWeapon = _pItem->GetEntry().prefabGUID;
		m_pCurrentItem = _pItem;
		m_currentWeaponGUID = *_pWeapon;
		return true;
	}

	//======================================================================================
	// 箱 : 今付いている武器を出す。一覧に無い武器はファイルの名前で出す
	//======================================================================================
	void AttachmentPoint::RefreshBox(Engine::GameObject::ObjectContext& a_context)
	{
		std::string _name = "EMPTY";
		Core::GUID _icon = {};
		if (m_pCurrentItem)
		{
			_name = m_pCurrentItem->GetEntry().name;
			_icon = m_pCurrentItem->GetEntry().iconGUID;
		}
		else if (m_currentWeaponGUID.IsValid() && a_context.pServices && a_context.pServices->pAssetDatabase)
		{
			_name = a_context.pServices->pAssetDatabase->GetFileNameFromGUID(m_currentWeaponGUID);
		}

		SetDecorationText(a_context, m_boxButtonGUID, DECO_SLOT, GetMountLabel());
		SetDecorationText(a_context, m_boxButtonGUID, DECO_NAME, _name);
		SetDecorationImage(a_context, m_boxButtonGUID, DECO_ICON, _icon);
	}

	//======================================================================================
	// 取り付け口
	//======================================================================================
	const char* AttachmentPoint::GetMountLabel() const
	{
		switch (m_mount)
		{
		case Component::EWeaponMount::RightHand:		return "R-ARM";
		case Component::EWeaponMount::LeftHand:			return "L-ARM";
		case Component::EWeaponMount::RightShoulder:	return "R-BACK";
		case Component::EWeaponMount::LeftShoulder:		return "L-BACK";
		default:										return "";
		}
	}

	bool AttachmentPoint::IsShoulder() const
	{
		return m_mount == Component::EWeaponMount::RightShoulder || m_mount == Component::EWeaponMount::LeftShoulder;
	}

	//======================================================================================
	// シリアライズ
	//--------------------------------------------------------------------------------------
	// 取り付け口を先に読む(アイテムの種類が取り付け口で決まるため)
	//======================================================================================
	void AttachmentPoint::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& /*a_context*/)
	{
		a_ar.Field("Mount", m_mount);
		a_ar.GUIDField("BoxButtonGUID", m_boxButtonGUID);

		a_ar.Field("CameraPos", m_cameraState.pos);
		a_ar.Field("CameraRot", m_cameraState.rot);
		a_ar.Field("CameraFocusDistance", m_cameraState.focusDistance);
		a_ar.Field("CameraRate", m_cameraState.rate);

		size_t _count = m_upAttachmentItems.size();
		if (a_ar.BeginArray("Items", _count))
		{
			if (a_ar.IsLoading())
			{
				m_upAttachmentItems.clear();
				for (size_t _i = 0; _i < _count; ++_i) m_upAttachmentItems.push_back(CreateItem());
			}
			for (size_t _i = 0; _i < _count; ++_i)
			{
				if (!a_ar.BeginObject(_i)) continue;
				m_upAttachmentItems[_i]->Archive(a_ar);
				a_ar.EndObject();
			}
			a_ar.EndArray();
		}

		if (a_ar.IsLoading())
		{
			m_pCurrentItem = nullptr;
			m_currentWeaponGUID = {};
			++m_itemRevision;
		}
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	void AttachmentPoint::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		Engine::EditorField::Header("Mount");
		if (Engine::EditorField::Field("Mount", m_mount))
		{
			// 手と肩でアイテムの種類が変わるので作り直す
			RebuildItemKind();
			ReloadItems(a_context);
		}
		Picker::DrawCombo<UIButton>("BoxButton", a_context.pObjectManager, m_boxButtonGUID);
		Engine::EditorField::Tooltip("全体の画面の箱。押すとこの取り付け口へ寄る。飾り : Slot / Name / Icon");
		Engine::EditorField::Value("Current", "%s", m_pCurrentItem ? m_pCurrentItem->GetEntry().name.c_str() : "(none)");

		DrawCameraInspector(a_context);
		DrawItemInspector(a_context);
	}

	void AttachmentPoint::DrawCameraInspector(Engine::GameObject::ObjectContext& a_context)
	{
		Engine::EditorField::Header("Camera");
		Engine::EditorField::Field("Pos", m_cameraState.pos, 0.01f);
		Engine::EditorField::Field("Rot", m_cameraState.rot);
		Engine::EditorField::Field("FocusDistance (m)", m_cameraState.focusDistance, 0.05f, 0.1f, 1000.0f);
		Engine::EditorField::Field("Rate", m_cameraState.rate, 0.1f, 0.0f, 60.0f);
		Engine::EditorField::Tooltip("この姿勢へ寄る速さ(指数減衰の係数)。0 ならすぐに移る");

		// 寄って確かめる : 親のリストにこの項目を選ばせる(カメラは GarageSequence が目標値へ寄せる)
		auto* _pList = Core::TypeInfo::Cast<AttachmentPointList>(RefObjectManager() ? RefObjectManager()->RefObject(GetParentHandle()) : nullptr);
		if (Engine::EditorField::Button("Preview") && _pList) _pList->ReserveSelect(GetGUID());
		Engine::EditorField::SameLine();

		// 今のカメラを写す : 進行役(リストの親)が動かしているカメラの位置と向き・ピント
		auto* _pSequence = (_pList && RefObjectManager()) ? Core::TypeInfo::Cast<GarageSequence>(RefObjectManager()->RefObject(_pList->GetParentHandle())) : nullptr;
		if (Engine::EditorField::Button("Capture Camera") && _pSequence && a_context.pWorld)
		{
			auto& _world = *a_context.pWorld;
			const Engine::ECS::Entity _camera = _world.GetEntity(_pSequence->GetCameraGUID());
			if (_world.IsAliveEntity(_camera))
			{
				if (const auto* _pTrans = _world.RefData<Component::LocalTransformComponent>(_camera))
				{
					m_cameraState.pos = _pTrans->pos;
					m_cameraState.rot = _pTrans->quat;
				}
				if (_world.HasComponent<Component::FocusParamComponent>(_camera))
				{
					m_cameraState.focusDistance = _world.RefData<Component::FocusParamComponent>(_camera)->focusDistance;
				}
			}
		}
		Engine::EditorField::Tooltip("Preview : この取り付け口へ寄る / Capture Camera : 今のカメラの位置・向き・ピントを目標値にする");
		if (!_pList) Engine::EditorField::WarningText("AttachmentPointList の子に置くこと");
	}

	void AttachmentPoint::DrawItemInspector(Engine::GameObject::ObjectContext& a_context)
	{
		Engine::EditorField::Header(IsShoulder() ? "Items (Shoulder)" : "Items (Hand)");

		bool _isChanged = false;
		int _removeIndex = -1;
		for (size_t _i = 0; _i < m_upAttachmentItems.size(); ++_i)
		{
			Engine::EditorField::IDScope _id(static_cast<int>(_i));
			_isChanged |= m_upAttachmentItems[_i]->DrawInspector(a_context);
			if (Engine::EditorField::DeleteSmallButton("Remove")) _removeIndex = static_cast<int>(_i);
			Engine::EditorField::Line();
		}
		if (_removeIndex >= 0)
		{
			m_upAttachmentItems.erase(m_upAttachmentItems.begin() + _removeIndex);
			++m_itemRevision;
			_isChanged = true;
		}
		if (Engine::EditorField::CreateButton("Add Item"))
		{
			m_upAttachmentItems.push_back(CreateItem());
			++m_itemRevision;
			_isChanged = true;
		}

		if (_isChanged) ReloadItems(a_context);
	}
}
