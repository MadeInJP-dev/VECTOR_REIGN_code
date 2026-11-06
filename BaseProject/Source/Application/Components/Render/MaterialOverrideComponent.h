#pragma once

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/EditorField/EditorField.h"
#include "Engine/ECS/World/World.h"

#include "Application/Components/Render/ModelComponent.h"

namespace App::Component
{
	//==========================================================================================
	// MaterialOverrideComponent
	//
	// このエンティティだけ、モデルの枠のマテリアルを差し替える。
	// 解決の順は「ここ → モデルの既定 → 取り込んだマテリアル」(Resource::Model::ResolveMaterial)。
	//
	// ・枠はモデルの中のマテリアルの番号(名前から作る)で指すので、モデルを書き出し直して
	//   マテリアルの並びが変わっても同じ枠を指す
	// ・保存するのは枠とマテリアルの GUID。ハンドルは MaterialOverrideFixupSystem が読み込み後に引く
	// ・プレハブにはバイト列で写されるので、可変長の配列ではなく固定長で持つ
	// ・差し替えが要るエンティティにだけ付ける(ModelComponent は重くしない)
	//==========================================================================================
	struct MaterialOverrideComponent
	{
		// 差し替えられる枠の数の上限
		static constexpr uint32_t MAX_OVERRIDES = 8;

		// 差し替え1つぶん(保存する値)
		struct Entry
		{
			uint32_t	slotID = 0;				// 枠(モデルの中のマテリアルの番号)
			Core::GUID	materialGUID = {};		// 差し替えるマテリアルアセット
		};

		uint32_t count = 0;															// 使っている数
		std::array<Entry, MAX_OVERRIDES> entries = {};								// 保存する値
		std::array<Engine::Resource::MaterialSlotOverride, MAX_OVERRIDES> resolved = {};	// 実行時の値(枠とハンドル。保存しない)

		/// <summary>
		/// 描画へ渡す差し替えの並び
		/// </summary>
		/// <returns>使っている数だけの並び</returns>
		std::span<const Engine::Resource::MaterialSlotOverride> GetOverrides() const
		{
			return { resolved.data(), (std::min)(count, MAX_OVERRIDES) };
		}
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::MaterialOverrideComponent>
{
	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::MaterialOverrideComponent& _comp = Engine::EditorField::RefValue<App::Component::MaterialOverrideComponent>(a_pData);

		size_t _count = _comp.count;
		if (a_ar.BeginArray("entries", _count))
		{
			_count = (std::min)(_count, static_cast<size_t>(App::Component::MaterialOverrideComponent::MAX_OVERRIDES));
			for (size_t _i = 0; _i < _count; ++_i)
			{
				if (!a_ar.BeginObject(_i)) continue;
				a_ar.Field("slotID", _comp.entries[_i].slotID);
				a_ar.Field("materialGUID", _comp.entries[_i].materialGUID);
				a_ar.EndObject();
			}
			a_ar.EndArray();
		}
		if (a_ar.IsLoading()) _comp.count = static_cast<uint32_t>(_count);
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::MaterialOverrideComponent& _comp = Engine::EditorField::RefValue<App::Component::MaterialOverrideComponent>(a_context.pData);
		auto& _services = *a_context.pWorld->RefEngineServices();

		//------------------------------------------------------------------------------
		// 枠の名前はエンティティのモデルから引く(プレハブ編集などで引けなければ番号のまま出す)
		//------------------------------------------------------------------------------
		const Engine::Resource::Model* _pModel = nullptr;
		if (a_context.entity != Engine::ECS::Limits::INVALID_ENTITY)
		{
			if (const auto* _pModelComp = a_context.pWorld->RefData<App::Component::ModelComponent>(a_context.entity))
			{
				_pModel = _services.pResourceManager->Get(_pModelComp->handle);
			}
		}
		const auto _slotName = [&](uint32_t a_slotID) -> std::string
			{
				if (!_pModel) return "#" + std::to_string(a_slotID);
				const int _slot = _pModel->FindMaterialSlot(a_slotID);
				if (_slot < 0) return "(missing) #" + std::to_string(a_slotID);
				const auto* _pMaterial = _services.pResourceManager->Get(_pModel->GetMaterialHandles()[_slot]);
				return (_pMaterial && !_pMaterial->name.empty()) ? _pMaterial->name : ("[" + std::to_string(_slot) + "]");
			};

		bool _isChanged = false;
		int _removeIndex = -1;
		_comp.count = (std::min)(_comp.count, App::Component::MaterialOverrideComponent::MAX_OVERRIDES);
		for (uint32_t _i = 0; _i < _comp.count; ++_i)
		{
			auto& _entry = _comp.entries[_i];
			Engine::EditorField::IDScope _idScope(static_cast<int>(_i));

			// 枠 : モデルが引ければ名前の一覧から選ぶ
			if (_pModel)
			{
				Engine::EditorField::ComboScope _combo("Slot", _slotName(_entry.slotID).c_str());
				if (_combo)
				{
					for (const uint32_t _id : _pModel->GetMaterialIDs())
					{
						const std::string _itemLabel = _slotName(_id) + "##" + std::to_string(_id);
						if (Engine::EditorField::Selectable(_itemLabel.c_str(), _id == _entry.slotID))
						{
							_entry.slotID = _id;
							_isChanged = true;
						}
					}
				}
			}
			else
			{
				_isChanged |= Engine::EditorField::Field("Slot ID", _entry.slotID);
			}

			_isChanged |= Engine::EditorField::AssetField(_services, "Material", Engine::Resource::EAssetType::Material, _entry.materialGUID);
			if (Engine::EditorField::Button("Remove")) _removeIndex = static_cast<int>(_i);

			Engine::EditorField::Line();
		}

		if (_removeIndex >= 0)
		{
			for (uint32_t _i = static_cast<uint32_t>(_removeIndex); _i + 1 < _comp.count; ++_i)
			{
				_comp.entries[_i] = _comp.entries[_i + 1];
			}
			--_comp.count;
			_isChanged = true;
		}

		if (_comp.count < App::Component::MaterialOverrideComponent::MAX_OVERRIDES && Engine::EditorField::CreateButton("Add Override"))
		{
			_comp.entries[_comp.count] = {};
			if (_pModel && !_pModel->GetMaterialIDs().empty()) _comp.entries[_comp.count].slotID = _pModel->GetMaterialIDs().front();
			++_comp.count;
			_isChanged = true;
		}

		// ハンドルは引き直しの経路(MaterialOverrideFixupSystem)に任せる。
		// プレハブ編集では実体が無く entity は INVALID なので、値の書き換えだけ行う
		if (_isChanged && a_context.entity != Engine::ECS::Limits::INVALID_ENTITY)
		{
			a_context.pWorld->ReserveRefreshEntity(a_context.entity);
		}
	}
};
