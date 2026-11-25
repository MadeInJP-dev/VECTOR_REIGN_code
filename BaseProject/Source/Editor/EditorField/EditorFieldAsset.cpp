#include "Engine/EditorField/EditorField.h"
#include "Editor/Helper/EditorHelper.h"
#include "EditorFieldInternal.h"

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"

#include "Engine/Resource/Data/Model/Model.h"
#include "Engine/Resource/Data/Texture/Texture.h"
#include "Engine/Resource/Data/Model/Animation/Animation.h"

//==========================================================================================
// EditorField のアセットを選ぶ欄 : アセット・モデルのノード・ボーンレイヤー・アニメーション
//==========================================================================================
namespace Engine::EditorField
{
	// 実装はエディターの部品(検索欄など)を使う
	using namespace ::Editor;
	using namespace Internal;

	//======================================================================================
	// アセット選択
	//
	// 1行に収める : コンボには選択中のアセット名を出し、
	// 置き場所と GUID はカーソルを乗せたときだけ出す
	//======================================================================================
	bool AssetPicker(
		const Engine::EngineServices& a_services,
		const char* a_label,
		Resource::EAssetType a_assetType,
		const GUID& a_currentGUID,
		GUID& a_outSelectedGUID
	)
	{
		if (!a_services.pAssetDatabase)
		{
			ErrorText("AssetDatabase is not available");
			return false;
		}
		auto& _assetDB = *a_services.pAssetDatabase;

		// 現在の選択 : ハンドルを持たない前提なのでGUIDから名前を引く
		// 未設定のときは引かない : インスペクターが毎フレーム描くので、引くたびにログが出る
		const auto* _pCurrentProp = a_currentGUID.IsValid() ? _assetDB.GetAssetProperty(a_currentGUID) : nullptr;
		std::string _preview = "None";
		if (_pCurrentProp)
		{
			_preview = _pCurrentProp->fileName;
		}
		else if (a_currentGUID.IsValid())
		{
			// GUID はあるのに一覧に無い : 消されたか、まだ読み込まれていない
			_preview = "(missing) " + a_currentGUID.String().substr(0, 8);
		}

		Row _row(a_label);
		const bool _isOpen = ImGui::BeginCombo(_row.ID(), _preview.c_str());
		_row.Finish();

		if (!_isOpen)
		{
			// 同名のアセットが別フォルダにあり得るので、置き場所まで出す
			if (_pCurrentProp)
			{
				Tooltip("%s\n%s\n%s", Resource::GetAssetTypeName(a_assetType), _pCurrentProp->filePath.c_str(), a_currentGUID.String().c_str());
			}
			else
			{
				Tooltip("%s", Resource::GetAssetTypeName(a_assetType));
			}
			return false;
		}

		bool _isChanged = false;

		// 数が増えると探せなくなるので名前で絞り込めるようにする
		const std::string& _search = EditorHelper::DrawSearchBox();

		const auto& _assetList = _assetDB.GetTypeMetaVec(a_assetType);

		// 同名のアセットは名前だけでは選び分けられないので、置き場所を添える対象を先に拾う
		const auto _duplicatedSet = CollectDuplicatedNames(
			_assetList, [](const Resource::AssetProperty& a_prop) { return a_prop.fileName; });

		for (size_t _i = 0; _i < _assetList.size(); ++_i)
		{
			const auto& _prop = _assetList[_i];

			// 同名が並ぶときはフォルダ名で絞り込めたほうが早いので、パスも検索対象にする
			if (!EditorHelper::IsMatchSearch(_search, _prop.fileName) &&
				!EditorHelper::IsMatchSearch(_search, _prop.filePath)) continue;

			const bool _isSelected = (a_currentGUID == _prop.guid);

			// 同名でもImGuiのIDがぶつからないようにする。
			// Selectable のIDはラベル文字列から作られるので、名前が同じだと
			// 別のアセットが同じ項目として扱われてしまう
			ImGui::PushID(static_cast<int>(_i));

			const std::string _label = MakeUniqueLabel(
				_duplicatedSet, _prop.fileName, Core::File::GetDirFromPath(_prop.filePath));

			if (ImGui::Selectable(_label.c_str(), _isSelected))
			{
				a_outSelectedGUID = _prop.guid;
				_isChanged = true;
			}

			// コンボボックスを開いた際、現在の選択アイテムまで自動スクロールする
			// (絞り込み中は検索欄に入力しているので、そちらからフォーカスを奪わない)
			if (_isSelected && _search.empty())
			{
				ImGui::SetItemDefaultFocus();
			}

			ImGui::PopID();
		}
		ImGui::EndCombo();

		return _isChanged;
	}

	bool AssetField(
		const Engine::EngineServices& a_services,
		const char* a_label,
		Resource::EAssetType a_assetType,
		GUID& a_inoutGUID
	)
	{
		Core::GUID _selectedGUID = {};
		if (!AssetPicker(a_services, a_label, a_assetType, a_inoutGUID, _selectedGUID))
		{
			return false;
		}

		a_inoutGUID = _selectedGUID;
		return true;
	}

	//--------------------------------------------------------------------------------------
	// モデルのノード
	//--------------------------------------------------------------------------------------
	bool ModelNodeField(
		const char* a_label,
		const Resource::Model* a_pModel,
		UINT& a_inoutNodeIndex,
		UINT& a_inoutNodeNameHash
	)
	{
		if (!a_pModel)
		{
			WarningText("Model Resource is null.");
			return false;
		}

		// モデルが管理する全ノード配列
		const auto& _nodes = a_pModel->GetOriginalNodeVec();

		// 現在選択されているノード名を表示用として取得。
		// 同名のノードがあるモデルもあるので、番号まで出して区別できるようにする
		std::string _currentNodeName = "None";
		if (a_inoutNodeIndex < _nodes.size())
		{
			_currentNodeName = _nodes[a_inoutNodeIndex].name +
				"   [#" + std::to_string(a_inoutNodeIndex) + "]";
		}

		bool _isChanged = false;

		if (ComboScope _combo{ a_label, _currentNodeName.c_str() })
		{
			// ボーンは数が多いので名前で絞り込めるようにする
			const std::string& _search = EditorHelper::DrawSearchBox();

			// 同名のノードは名前だけでは選び分けられないので、番号を添える対象を先に拾う
			const auto _duplicatedSet = CollectDuplicatedNames(
				_nodes, [](const auto& a_node) { return a_node.name; });

			for (size_t _i = 0; _i < _nodes.size(); ++_i)
			{
				if (!EditorHelper::IsMatchSearch(_search, _nodes[_i].name)) continue;

				bool _isSelected = (a_inoutNodeIndex == _i);

				// 同名でもImGuiのIDがぶつからないようにする
				ImGui::PushID(static_cast<int>(_i));

				const std::string _label = MakeUniqueLabel(
					_duplicatedSet, _nodes[_i].name, "#" + std::to_string(_i));

				if (ImGui::Selectable(_label.c_str(), _isSelected))
				{
					a_inoutNodeNameHash = _nodes[_i].nodeNameHash;
					a_inoutNodeIndex = static_cast<UINT>(_i);
					_isChanged = true;
				}

				// 絞り込み中は検索欄からフォーカスを奪わない
				if (_isSelected && _search.empty())
				{
					ImGui::SetItemDefaultFocus();
				}

				ImGui::PopID();
			}
		}

		return _isChanged;
	}

	bool ModelNodeField(
		const char* a_label,
		const Resource::Model* a_pModel,
		std::string& a_inoutNodeName,
		UINT& a_inoutNodeNameHash
	)
	{
		if (!a_pModel)
		{
			WarningText("Model Resource is null.");
			return false;
		}

		const auto& _nodes = a_pModel->GetOriginalNodeVec();

		// 現在の選択表示
		const std::string _currentNodeName = a_inoutNodeName.empty() ? "None" : a_inoutNodeName;

		bool _isChanged = false;

		if (ComboScope _combo{ a_label, _currentNodeName.c_str() })
		{
			// ボーンは数が多いので名前で絞り込めるようにする
			const std::string& _search = EditorHelper::DrawSearchBox();

			// 同名のノードがあると一覧で見分けが付かないので、番号を添える対象を先に拾う。
			// ただしこの欄が持ち帰るのは名前(とそのハッシュ)なので、同名を選び分けても
			// 保存される値は同じになる。区別が要る場面ではインデックス版を使うこと
			const auto _duplicatedSet = CollectDuplicatedNames(
				_nodes, [](const auto& a_node) { return a_node.name; });

			for (size_t _i = 0; _i < _nodes.size(); ++_i)
			{
				const auto& _node = _nodes[_i];

				if (!EditorHelper::IsMatchSearch(_search, _node.name)) continue;

				bool _isSelected = (a_inoutNodeName == _node.name);

				// 同名でもImGuiのIDがぶつからないようにする
				ImGui::PushID(static_cast<int>(_i));

				const std::string _label = MakeUniqueLabel(
					_duplicatedSet, _node.name, "#" + std::to_string(_i));

				if (ImGui::Selectable(_label.c_str(), _isSelected))
				{
					a_inoutNodeName = _node.name;
					a_inoutNodeNameHash = _node.nodeNameHash;
					_isChanged = true;
				}

				// 絞り込み中は検索欄からフォーカスを奪わない
				if (_isSelected && _search.empty())
				{
					ImGui::SetItemDefaultFocus();
				}

				ImGui::PopID();
			}
		}

		return _isChanged;
	}

	//--------------------------------------------------------------------------------------
	// モデルのボーンレイヤー
	//--------------------------------------------------------------------------------------
	bool ModelBoneMaskField(
		const char* a_label,
		const Resource::Model* a_pModel,
		UINT& a_inoutNameHash
	)
	{
		if (!a_pModel)
		{
			WarningText("Model Resource is null.");
			return false;
		}

		// 現在の選択表示 : モデル側で消された・名前が変わったものは分かるようにする
		const auto* _pCurrent = a_pModel->FindBoneMask(a_inoutNameHash);
		std::string _preview = "None";
		if (_pCurrent)                  { _preview = _pCurrent->name; }
		else if (a_inoutNameHash != 0)  { _preview = "Missing (" + std::to_string(a_inoutNameHash) + ")"; }

		bool _isChanged = false;

		if (ComboScope _combo{ a_label, _preview.c_str() })
		{
			if (ImGui::Selectable("None", a_inoutNameHash == 0))
			{
				a_inoutNameHash = 0;
				_isChanged = true;
			}

			const auto& _maskVec = a_pModel->GetBoneMaskVec();
			for (size_t _i = 0; _i < _maskVec.size(); ++_i)
			{
				const auto& _mask = _maskVec[_i];
				bool _isSelected = (a_inoutNameHash == _mask.nameHash);

				ImGui::PushID(static_cast<int>(_i));
				if (ImGui::Selectable(_mask.name.c_str(), _isSelected))
				{
					a_inoutNameHash = _mask.nameHash;
					_isChanged = true;
				}
				if (_isSelected)
				{
					ImGui::SetItemDefaultFocus();
				}
				ImGui::PopID();
			}
		}

		return _isChanged;
	}

	//--------------------------------------------------------------------------------------
	// モデルのアニメーション
	//--------------------------------------------------------------------------------------
	namespace
	{
		// アニメーション選択コンボの本体
		// 選択結果だけを返す(書き込むかどうかは呼ぶ側が決める)
		bool ModelAnimationFieldImpl(
			const Engine::EngineServices& /*a_services*/,
			const char* a_label,
			const Resource::Model* a_pModel,
			const Resource::AnimationIndex& a_currentIndex,
			Resource::AnimationIndex& a_outSelected
		)
		{
			if (!a_pModel) { return false; }

			// モデルの中の番号の並び(0 から数だけ)
			std::vector<Resource::AnimationIndex> _handleVec = {};
			_handleVec.reserve(a_pModel->GetAnimationCount());
			for (size_t _i = 0; _i < a_pModel->GetAnimationCount(); ++_i) _handleVec.push_back(Resource::AnimationIndex(static_cast<uint16_t>(_i)));

			// 番号から名前を引く。取れなければ空(この後の一覧では飛ばす)
			auto _animName = [a_pModel](const auto& a_ref) -> std::string
			{
				const auto* _pAnim = a_pModel->GetAnimation(a_ref);
				return _pAnim ? _pAnim->name : std::string();
			};

			// 現在の再生アニメ名をプレビューにする。
			// 同名のアニメを持つモデルもあるので、そのときは番号まで出す
			std::string _viewName = "None";
			for (size_t _i = 0; _i < _handleVec.size(); ++_i)
			{
				if (!(_handleVec[_i] == a_currentIndex)) continue;

				_viewName = _animName(_handleVec[_i]) + "   [#" + std::to_string(_i) + "]";
				break;
			}

			bool _isChanged = false;

			if (ComboScope _combo{ a_label, _viewName.c_str() })
			{
				// 名前で絞り込めるようにする
				const std::string& _search = EditorHelper::DrawSearchBox();

				// 同名のアニメは名前だけでは選び分けられないので、番号を添える対象を先に拾う
				const auto _duplicatedSet = CollectDuplicatedNames(_handleVec, _animName);

				for (size_t _i = 0; _i < _handleVec.size(); ++_i)
				{
					const auto& _ref = _handleVec[_i];

					const auto* _pAnim = a_pModel->GetAnimation(_ref);
					if (!_pAnim) continue;

					if (!EditorHelper::IsMatchSearch(_search, _pAnim->name)) continue;

					bool _isSelected = (_ref == a_currentIndex);

					// 同名でもImGuiのIDがぶつからないようにする
					ImGui::PushID(static_cast<int>(_i));

					const std::string _label = MakeUniqueLabel(
						_duplicatedSet, _pAnim->name, "#" + std::to_string(_i));

					if (ImGui::Selectable(_label.c_str(), _isSelected))
					{
						a_outSelected = _ref;
						_isChanged = true;
					}

					// コンボボックスを開いた際、現在の選択アイテムまで自動スクロールする
					// (絞り込み中は検索欄からフォーカスを奪わない)
					if (_isSelected && _search.empty())
					{
						ImGui::SetItemDefaultFocus();
					}

					ImGui::PopID();
				}
			}

			return _isChanged;
		}
	}

	bool ModelAnimationField(
		const Engine::EngineServices& a_services,
		const char* a_label,
		const Resource::Model* a_pModel,
		Resource::AnimationIndex& a_inoutIndex
	)
	{
		Resource::AnimationIndex _selected = {};
		if (!ModelAnimationFieldImpl(a_services, a_label, a_pModel, a_inoutIndex, _selected))
		{
			return false;
		}

		a_inoutIndex = _selected;
		return true;
	}
}
