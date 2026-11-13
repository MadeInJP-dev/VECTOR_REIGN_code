#include "AnimatorEdit.h"

#include "Engine/EditorField/EditorField.inl"
#include "Editor/Helper/EditorHelper.h"

#include "Engine/Graphics/Animation/Animator/Animator.h"
#include "Engine/Graphics/Animation/Animator/AnimatorLayer/AnimatorGraph/AnimatorGraph.h"
#include "Engine/Graphics/Animation/Animator/IO/AnimatorIO.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

namespace Editor::Inspector
{
	namespace
	{
		namespace Anim = Engine::Graphics::Animation;

		// ImNodes のリンクの ID はノード・ピンと重ならないよう、この値から振る
		constexpr int LINK_ID_BASE = 1 << 24;

		// ノード1つが使う ID の数(ノード・入力ピン・出力ピン)
		constexpr int IDS_PER_NODE = 3;

		// グラフの描画領域の高さ
		constexpr float GRAPH_HEIGHT = 520.0f;

		//==================================================================================
		// レイヤー1枚ぶんのノードエディターの状態
		//
		// ImNodes の ID は int なので、ノードの GUID に番号を振って持つ(並びが変わっても同じ番号)。
		// リンクは毎フレーム描き直すので、その場で番号を振り、(遷移元, 矢印の番号)と対応させる
		//==================================================================================
		struct GraphView
		{
			// 遷移元ノードと、その中の矢印の番号
			struct LinkRef
			{
				Core::GUID srcGUID = {};
				size_t arrowIndex = 0;
			};

			ImNodesEditorContext* pContext = nullptr;
			std::unordered_map<Core::GUID, int> nodeIDs = {};
			int nextNodeID = 1;
			bool isApplyPositions = true;		// 次に描くとき、ノードの保存位置を ImNodes へ流す
			std::vector<LinkRef> links = {};	// 今フレームのリンク(ID - LINK_ID_BASE が添え字)

			GraphView() = default;
			~GraphView()
			{
				if (pContext) ImNodes::EditorContextFree(pContext);
			}
			GraphView(const GraphView&) = delete;
			GraphView& operator=(const GraphView&) = delete;

			/// <summary>ノードの ImNodes の ID を返す。無ければ振る(入力ピン = +1、出力ピン = +2)</summary>
			/// <param name="a_guid">ノードの GUID</param>
			/// <returns>ノードの ID</returns>
			int RequestNodeID(const Core::GUID& a_guid)
			{
				auto _it = nodeIDs.find(a_guid);
				if (_it != nodeIDs.end()) return _it->second;

				const int _id = nextNodeID;
				nextNodeID += IDS_PER_NODE;
				nodeIDs.emplace(a_guid, _id);
				return _id;
			}
		};

		//==================================================================================
		// アセット1つぶんのエディターの状態
		//==================================================================================
		struct EditorState
		{
			size_t selectedLayer = 0;

			// レイヤーごとのノードエディター(レイヤーは unique_ptr で持たれていて、アドレスが変わらない)
			std::unordered_map<const Anim::AnimatorLayer*, std::unique_ptr<GraphView>> views = {};

			// 読み込み回数 : 読み直されていたら、ノードエディターを作り直して保存位置を流し直す
			uint32_t appliedLoadCount = (std::numeric_limits<uint32_t>::max)();

			// 編集中の矢印
			Core::GUID editingSrcGUID = {};
			size_t editingArrowIndex = 0;
		};

		/// <summary>アセットごとのエディターの状態を返す(読み直されていたら作り直す)</summary>
		/// <param name="a_handle">アセットのハンドル</param>
		/// <param name="a_animator">アセット</param>
		/// <returns>状態</returns>
		EditorState& RefEditorState(const Handle<Anim::Animator>& a_handle, const Anim::Animator& a_animator)
		{
			static std::unordered_map<Resource::ID, EditorState> s_states;
			EditorState& _state = s_states[a_handle.id];
			if (_state.appliedLoadCount != a_animator.GetLoadCount())
			{
				_state.views.clear();
				_state.appliedLoadCount = a_animator.GetLoadCount();
			}
			return _state;
		}

		/// <summary>参照モデルを返す(無ければ nullptr)</summary>
		/// <param name="a_services">エンジンのサービス</param>
		/// <param name="a_animator">アニメーター</param>
		/// <returns>モデル</returns>
		const Resource::Model* GetModel(const Engine::EngineServices& a_services, const Anim::Animator& a_animator)
		{
			return a_services.pResourceManager->Get(a_animator.GetModelHandle());
		}

		/// <summary>パラメーターを選ぶ欄(0 は「なし」)</summary>
		/// <param name="a_label">欄の名前</param>
		/// <param name="a_animator">アニメーター</param>
		/// <param name="a_rHash">選んでいるパラメーターのハッシュ</param>
		/// <param name="a_isTypeAllowed">選択肢に出す型</param>
		/// <param name="a_hasNone">「なし」を出すか</param>
		/// <returns>選び直したら true</returns>
		bool ParamCombo(const char* a_label, const Anim::Animator& a_animator, UINT& a_rHash, const std::function<bool(Anim::EParamType)>& a_isTypeAllowed, bool a_hasNone)
		{
			const auto& _params = a_animator.GetParams();
			const uint32_t _index = Anim::FindParamIndex(_params, a_rHash);
			const char* _preview = (_index != Anim::ANIMATOR_INVALID_INDEX) ? _params[_index].name.c_str() : (a_rHash == 0 ? "(None)" : "(Missing)");

			bool _isChanged = false;
			if (Engine::EditorField::ComboScope _combo{ a_label, _preview })
			{
				if (a_hasNone && Engine::EditorField::Selectable("(None)", a_rHash == 0))
				{
					a_rHash = 0;
					_isChanged = true;
				}
				for (size_t _i = 0; _i < _params.size(); ++_i)
				{
					if (!a_isTypeAllowed(_params[_i].type)) continue;

					Engine::EditorField::IDScope _id(static_cast<int>(_i));
					const bool _isSelected = (_params[_i].hash == a_rHash);
					if (Engine::EditorField::Selectable(_params[_i].name.c_str(), _isSelected))
					{
						a_rHash = _params[_i].hash;
						_isChanged = true;
					}
					if (_isSelected) Engine::EditorField::SetItemDefaultFocus();
				}
			}
			return _isChanged;
		}

		/// <summary>入力を選ぶコンボ(型の合う入力だけを出す)</summary>
		/// <param name="a_label">欄の名前</param>
		/// <param name="a_animator">アニメーター</param>
		/// <param name="a_type">選べる型</param>
		/// <param name="a_rRef">選んでいる入力</param>
		/// <returns>選び直したら true</returns>
		bool InputRefCombo(const char* a_label, const Anim::Animator& a_animator, Anim::EAnimatorInputType a_type, Anim::AnimatorInputRef& a_rRef)
		{
			const auto& _inputs = a_animator.GetInputs();
			const uint32_t _index = a_animator.FindInputIndex(a_rRef.hash);
			const char* _preview = (_index != Anim::ANIMATOR_INVALID_INDEX) ? _inputs[_index].name.c_str() : (a_rRef.hash == 0 ? "(None)" : "(Missing)");

			const std::string _label = std::string(a_label) + " (" + Anim::GetAnimatorInputTypeName(a_type) + ")";
			bool _isChanged = false;
			if (Engine::EditorField::ComboScope _combo{ _label.c_str(), _preview })
			{
				if (Engine::EditorField::Selectable("(None)", a_rRef.hash == 0))
				{
					a_rRef.hash = 0;
					_isChanged = true;
				}
				for (size_t _i = 0; _i < _inputs.size(); ++_i)
				{
					if (_inputs[_i].type != a_type) continue;

					Engine::EditorField::IDScope _id(static_cast<int>(_i));
					const bool _isSelected = (_inputs[_i].hash == a_rRef.hash);
					if (Engine::EditorField::Selectable(_inputs[_i].name.c_str(), _isSelected))
					{
						a_rRef.hash = _inputs[_i].hash;
						_isChanged = true;
					}
					if (_isSelected) Engine::EditorField::SetItemDefaultFocus();
				}
			}
			return _isChanged;
		}

		/// <summary>名前を入れて作るポップアップ(開くのは呼ぶ側)</summary>
		/// <param name="a_popupID">ポップアップの ID</param>
		/// <param name="a_rName">入力中の名前</param>
		/// <returns>作るボタンが押されたら true</returns>
		bool NamePopup(const char* a_popupID, std::string& a_rName)
		{
			bool _isDecided = false;
			if (ImGui::BeginPopup(a_popupID))
			{
				Engine::EditorField::Field("Name", a_rName);
				if (Engine::EditorField::CreateButton("Create") && !a_rName.empty())
				{
					_isDecided = true;
					ImGui::CloseCurrentPopup();
				}
				Engine::EditorField::SameLine();
				if (Engine::EditorField::Button("Cancel")) ImGui::CloseCurrentPopup();
				ImGui::EndPopup();
			}
			return _isDecided;
		}

		//----------------------------------------------------------------------------------
		// 保存・参照モデル
		//----------------------------------------------------------------------------------

		/// <summary>保存ボタン : ファイルパスはハンドル → GUID → パスで引く</summary>
		/// <param name="a_services">エンジンのサービス</param>
		/// <param name="a_rAnimator">アニメーター</param>
		/// <param name="a_handle">ハンドル</param>
		void DrawSave(const Engine::EngineServices& a_services, Anim::Animator& a_rAnimator, const Handle<Anim::Animator>& a_handle)
		{
			if (!Engine::EditorField::Button("Save") || !a_services.pAssetDatabase) return;

			const auto _guid = a_services.pResourceManager->GetCache<Anim::Animator>(a_handle);
			const auto _path = a_services.pAssetDatabase->GetFilePathFromGUID(_guid);
			if (_path.empty()) return;

			Anim::AnimatorIO::Write(_path, a_rAnimator, *a_services.pResourceManager);
			ENGINE_LOG("%s : Save Animator", _path.c_str());
		}

		/// <summary>参照モデル。変えたらアニメーションを引き直す</summary>
		/// <param name="a_services">エンジンのサービス</param>
		/// <param name="a_rAnimator">アニメーター</param>
		void DrawModel(const Engine::EngineServices& a_services, Anim::Animator& a_rAnimator)
		{
			if (Engine::EditorField::AssetField<Resource::Model>(a_services, "Model", a_rAnimator.RefModelGUID(), a_rAnimator.RefModelHandle()))
			{
				a_rAnimator.ResolveReferences(*a_services.pResourceManager);
			}
		}

		//----------------------------------------------------------------------------------
		// パラメーター
		//----------------------------------------------------------------------------------

		/// <summary>パラメーターの一覧(既定値の編集・追加・削除)</summary>
		/// <param name="a_rAnimator">アニメーター</param>
		void DrawParams(Anim::Animator& a_rAnimator)
		{
			if (!Engine::EditorField::CollapsingHeader("Parameters", true)) return;

			UINT _removeHash = 0;
			for (size_t _i = 0; _i < a_rAnimator.GetParams().size(); ++_i)
			{
				const Anim::AnimatorParam& _param = a_rAnimator.GetParams()[_i];
				Anim::AnimatorParam* _pParam = a_rAnimator.RefParam(_param.hash);
				if (!_pParam) continue;

				Engine::EditorField::IDScope _id(static_cast<int>(_i));
				if (Engine::EditorField::DeleteSmallButton("x")) _removeHash = _pParam->hash;
				Engine::EditorField::SameLine();

				// 型と名前を出し、既定値を型に合わせて編集する(名前と型の変更は消して作り直す)
				const std::string _label = std::string("[") + std::string(magic_enum::enum_name(_pParam->type)) + "] " + _pParam->name;
				switch (_pParam->type)
				{
				case Anim::EParamType::Float:	Engine::EditorField::Field(_label.c_str(), _pParam->defaultFloat, 0.01f);	break;
				case Anim::EParamType::Int:		Engine::EditorField::Field(_label.c_str(), _pParam->defaultInt);			break;
				case Anim::EParamType::Bool:	Engine::EditorField::Field(_label.c_str(), _pParam->defaultBool);			break;
				case Anim::EParamType::Trigger:	Engine::EditorField::Text("%s", _label.c_str());							break;
				}
			}
			if (_removeHash != 0)
			{
				a_rAnimator.RemoveParam(_removeHash);
			}

			// 追加
			static std::string s_newName;
			static Anim::EParamType s_newType = Anim::EParamType::Float;
			if (Engine::EditorField::CreateButton("Add Parameter")) ImGui::OpenPopup("AddParamPopup");
			if (ImGui::BeginPopup("AddParamPopup"))
			{
				Engine::EditorField::Field("Name", s_newName);
				Engine::EditorField::Field("Type", s_newType);
				if (Engine::EditorField::CreateButton("Create") && !s_newName.empty())
				{
					a_rAnimator.AddParam(s_newName, s_newType);
					s_newName.clear();
					ImGui::CloseCurrentPopup();
				}
				Engine::EditorField::SameLine();
				if (Engine::EditorField::Button("Cancel")) ImGui::CloseCurrentPopup();
				ImGui::EndPopup();
			}
		}

		//----------------------------------------------------------------------------------
		// 入力
		//----------------------------------------------------------------------------------

		/// <summary>入力の一覧(名前・型の変更・追加・削除)。並びが値の枠の番号になる</summary>
		/// <param name="a_rAnimator">アニメーター</param>
		void DrawInputs(Anim::Animator& a_rAnimator)
		{
			if (!Engine::EditorField::CollapsingHeader("Inputs")) return;
			Engine::EditorField::HelpText("Continuous values written by the game every frame for the pose modifiers.");

			UINT _removeHash = 0;
			UINT _renameHash = 0;
			std::string _renameTo;
			UINT _retypeHash = 0;
			Anim::EAnimatorInputType _retypeTo = Anim::EAnimatorInputType::Float;
			for (size_t _i = 0; _i < a_rAnimator.GetInputs().size(); ++_i)
			{
				const Anim::AnimatorInputDef& _input = a_rAnimator.GetInputs()[_i];
				Engine::EditorField::IDScope _id(static_cast<int>(_i));

				if (Engine::EditorField::DeleteSmallButton("x")) _removeHash = _input.hash;
				Engine::EditorField::SameLine();

				// 名前と型は、書き換えると参照の付け替えが要るので、確定してから Animator に任せる
				std::string _name = _input.name;
				if (Engine::EditorField::Field((std::to_string(_i) + " Name").c_str(), _name) && !_name.empty())
				{
					_renameHash = _input.hash;
					_renameTo = _name;
				}
				Anim::EAnimatorInputType _type = _input.type;
				if (Engine::EditorField::Field("Type", _type))
				{
					_retypeHash = _input.hash;
					_retypeTo = _type;
				}
			}
			if (_removeHash != 0) a_rAnimator.RemoveInput(_removeHash);
			if (_renameHash != 0) a_rAnimator.RenameInput(_renameHash, _renameTo);
			if (_retypeHash != 0) a_rAnimator.SetInputType(_retypeHash, _retypeTo);

			// 追加
			static std::string s_newName;
			static Anim::EAnimatorInputType s_newType = Anim::EAnimatorInputType::Float;
			if (Engine::EditorField::CreateButton("Add Input")) ImGui::OpenPopup("AddInputPopup");
			if (ImGui::BeginPopup("AddInputPopup"))
			{
				Engine::EditorField::Field("Name", s_newName);
				Engine::EditorField::Field("Type", s_newType);
				if (Engine::EditorField::CreateButton("Create") && !s_newName.empty())
				{
					a_rAnimator.AddInput(s_newName, s_newType);
					s_newName.clear();
					ImGui::CloseCurrentPopup();
				}
				Engine::EditorField::SameLine();
				if (Engine::EditorField::Button("Cancel")) ImGui::CloseCurrentPopup();
				ImGui::EndPopup();
			}
		}

		//----------------------------------------------------------------------------------
		// ポーズ処理の列
		//----------------------------------------------------------------------------------

		/// <summary>ノードを名前で選ぶ欄(参照モデルのノードから)</summary>
		/// <param name="a_label">欄の名前</param>
		/// <param name="a_pModel">参照モデル</param>
		/// <param name="a_rName">ノード名</param>
		/// <returns>選び直したら true</returns>
		bool NodeNameField(const char* a_label, const Resource::Model* a_pModel, std::string& a_rName)
		{
			UINT _hash = a_rName.empty() ? 0 : Core::String::ToHash(a_rName);
			return Engine::EditorField::ModelNodeField(a_label, a_pModel, a_rName, _hash);
		}

		/// <summary>加算の設定</summary>
		/// <param name="a_pModel">参照モデル</param>
		/// <param name="a_rSettings">設定</param>
		/// <param name="a_rIsNodeChanged">ノードを選び直したら true にする</param>
		void DrawAdditivePoseSettings(const Resource::Model* a_pModel, Anim::AdditivePoseSettings& a_rSettings, bool& a_rIsNodeChanged)
		{
			Engine::EditorField::Field("Master Weight", a_rSettings.masterWeight, 0.01f, 0.0f, 1.0f);
			Engine::EditorField::Field("Yaw Limit (deg)", a_rSettings.yawLimitDeg, 0.5f, 0.0f, 180.0f);
			Engine::EditorField::Field("Pitch Limit (deg)", a_rSettings.pitchLimitDeg, 0.5f, 0.0f, 90.0f);
			Engine::EditorField::Field("Follow Rate", a_rSettings.followRate, 0.1f, 0.0f);
			Engine::EditorField::Field("Lag Stiffness", a_rSettings.lagStiffness, 0.1f, 0.0f);
			Engine::EditorField::Field("Lag Damping", a_rSettings.lagDamping, 0.1f, 0.0f);
			Engine::EditorField::Field("Lag Scale", a_rSettings.lagScale, 0.001f, 0.0f);
			Engine::EditorField::Field("Lag Limit (deg)", a_rSettings.lagLimitDeg, 0.5f, 0.0f, 90.0f);
			Engine::EditorField::Field("Lag Arm Scale", a_rSettings.lagArmScale, 0.01f, 0.0f);
			Engine::EditorField::Field("Lag Leg Scale", a_rSettings.lagLegScale, 0.01f, 0.0f);
			Engine::EditorField::Field("Air Blend Rate", a_rSettings.airBlendRate, 0.1f, 0.0f);
			// 前のめりの最大角 : 段階の入力(Lean Level)の値で選ぶ
			Engine::EditorField::Header("Lean Levels (deg)");
			int _removeLevel = -1;
			for (size_t _l = 0; _l < a_rSettings.leanLevelDegs.size(); ++_l)
			{
				Engine::EditorField::IDScope _id(static_cast<int>(_l));
				if (Engine::EditorField::DeleteSmallButton("x")) _removeLevel = static_cast<int>(_l);
				Engine::EditorField::SameLine();
				Engine::EditorField::Field(("Level " + std::to_string(_l)).c_str(), a_rSettings.leanLevelDegs[_l], 0.5f, 0.0f, 90.0f);
			}
			if (_removeLevel >= 0) a_rSettings.leanLevelDegs.erase(a_rSettings.leanLevelDegs.begin() + _removeLevel);
			if (Engine::EditorField::CreateButton("Add Lean Level")) a_rSettings.leanLevelDegs.push_back(a_rSettings.leanLevelDegs.empty() ? 0.0f : a_rSettings.leanLevelDegs.back());

			Engine::EditorField::Field("Lean Full Speed", a_rSettings.leanFullSpeed, 0.1f, 0.0f);
			Engine::EditorField::Field("Lean Stiffness", a_rSettings.leanStiffness, 0.1f, 0.0f);
			Engine::EditorField::Field("Lean Damping", a_rSettings.leanDamping, 0.1f, 0.0f);

			Engine::EditorField::Header("Bones");
			int _remove = -1;
			for (size_t _b = 0; _b < a_rSettings.bones.size(); ++_b)
			{
				Anim::AdditivePoseSettings::Bone& _bone = a_rSettings.bones[_b];
				Engine::EditorField::IDScope _id(static_cast<int>(_b));
				a_rIsNodeChanged |= NodeNameField("Node", a_pModel, _bone.nodeName);
				Engine::EditorField::Field("Channel", _bone.channel);
				Engine::EditorField::Field("Share", _bone.share, 0.01f, 0.0f, 1.0f);
				if (_bone.channel != Anim::EAdditiveChannel::Aim && _bone.channel != Anim::EAdditiveChannel::AimArm)
				{
					Engine::EditorField::Field("Axis Scale", _bone.axisScale, 0.01f);
				}
				if (Engine::EditorField::DeleteSmallButton("Remove Bone")) _remove = static_cast<int>(_b);
				Engine::EditorField::Line();
			}
			if (_remove >= 0) a_rSettings.bones.erase(a_rSettings.bones.begin() + _remove);
			if (Engine::EditorField::CreateButton("Add Bone"))
			{
				a_rSettings.bones.emplace_back();
				a_rIsNodeChanged = true;
			}
		}

		/// <summary>腰のひねりの設定</summary>
		/// <param name="a_pModel">参照モデル</param>
		/// <param name="a_rSettings">設定</param>
		/// <param name="a_rIsNodeChanged">ノードを選び直したら true にする</param>
		void DrawLowerBodyTurnSettings(const Resource::Model* a_pModel, Anim::LowerBodyTurnSettings& a_rSettings, bool& a_rIsNodeChanged)
		{
			a_rIsNodeChanged |= NodeNameField("Pivot Node", a_pModel, a_rSettings.pivotNodeName);
			a_rIsNodeChanged |= NodeNameField("Counter Node", a_pModel, a_rSettings.counterNodeName);
			Engine::EditorField::Slider("Turn Rate", a_rSettings.turnRate, 0.0f, 30.0f, "%.1f");
			Engine::EditorField::Slider("Min Move Speed", a_rSettings.minMoveSpeed, 0.0f, 5.0f, "%.2f");
		}

		/// <summary>構えの設定</summary>
		/// <param name="a_animator">アニメーター(効きのパラメーターを選ぶ)</param>
		/// <param name="a_pModel">参照モデル</param>
		/// <param name="a_rSettings">設定</param>
		/// <param name="a_rIsNodeChanged">ノードを選び直したら true にする</param>
		void DrawFixedPoseSettings(const Anim::Animator& a_animator, const Resource::Model* a_pModel, Anim::FixedPoseSettings& a_rSettings, bool& a_rIsNodeChanged)
		{
			Engine::EditorField::Slider("Weight", a_rSettings.weight, 0.0f, 1.0f, "%.2f");
			ParamCombo("Weight Param", a_animator, a_rSettings.weightParamHash, [](Anim::EParamType a_type) { return a_type == Anim::EParamType::Float; }, true);
			Engine::EditorField::Slider("Blend Rate", a_rSettings.blendRate, 0.0f, 30.0f, "%.1f");

			Engine::EditorField::Header("Bones");
			int _remove = -1;
			for (size_t _b = 0; _b < a_rSettings.bones.size(); ++_b)
			{
				Anim::FixedPoseSettings::Bone& _bone = a_rSettings.bones[_b];
				Engine::EditorField::IDScope _id(static_cast<int>(_b));
				a_rIsNodeChanged |= NodeNameField("Node", a_pModel, _bone.nodeName);
				Engine::EditorField::Field("Rotation (deg)", _bone.rotationDeg);
				Engine::EditorField::Field("Offset (m)", _bone.offset, 0.005f);
				if (Engine::EditorField::DeleteSmallButton("Remove Bone")) _remove = static_cast<int>(_b);
				Engine::EditorField::Line();
			}
			if (_remove >= 0) a_rSettings.bones.erase(a_rSettings.bones.begin() + _remove);
			if (Engine::EditorField::CreateButton("Add Bone"))
			{
				a_rSettings.bones.emplace_back();
				a_rIsNodeChanged = true;
			}
		}

		/// <summary>ポーズ処理の列(追加・削除・並べ替え・有効・種類ごとの設定)</summary>
		/// <param name="a_services">エンジンのサービス</param>
		/// <param name="a_rAnimator">アニメーター</param>
		void DrawPoseModifiers(const Engine::EngineServices& a_services, Anim::Animator& a_rAnimator)
		{
			if (!Engine::EditorField::CollapsingHeader("Pose Modifiers")) return;
			Engine::EditorField::HelpText("Applied in order after the layers are composited.");

			const Resource::Model* _pModel = GetModel(a_services, a_rAnimator);
			auto& _modifiers = a_rAnimator.RefPoseModifiers();

			bool _isStructureChanged = false;
			bool _isNodeChanged = false;
			int _moveFrom = -1;
			int _moveTo = -1;
			int _remove = -1;
			for (size_t _i = 0; _i < _modifiers.size(); ++_i)
			{
				Anim::PoseModifier& _modifier = _modifiers[_i];
				Engine::EditorField::IDScope _id(static_cast<int>(_i));

				if (Engine::EditorField::SmallButton("^") && _i > 0) { _moveFrom = static_cast<int>(_i); _moveTo = static_cast<int>(_i) - 1; }
				Engine::EditorField::SameLine();
				if (Engine::EditorField::SmallButton("v") && _i + 1 < _modifiers.size()) { _moveFrom = static_cast<int>(_i); _moveTo = static_cast<int>(_i) + 1; }
				Engine::EditorField::SameLine();
				if (Engine::EditorField::DeleteSmallButton("x")) _remove = static_cast<int>(_i);
				Engine::EditorField::SameLine();

				const std::string _label = std::to_string(_i) + " : " + _modifier.name + "  [" + Anim::GetPoseModifierTypeName(_modifier.settings) + "]";
				if (!ImGui::TreeNode(_label.c_str())) continue;

				Engine::EditorField::Field("Name", _modifier.name);
				Engine::EditorField::Field("Enabled", _modifier.isEnabled);

				// 使う入力(型の合う入力から選ぶ)
				bool _isInputChanged = false;
				Anim::ForEachPoseModifierInputRef(_modifier, [&a_rAnimator, &_isInputChanged](const char* a_label, Anim::EAnimatorInputType a_type, Anim::AnimatorInputRef& a_rRef)
					{
						_isInputChanged |= InputRefCombo(a_label, a_rAnimator, a_type, a_rRef);
					});
				if (_isInputChanged) a_rAnimator.ResolveInputIndices();

				struct Visitor
				{
					const Anim::Animator& animator;
					const Resource::Model* pModel;
					bool& rIsNodeChanged;

					void operator()(Anim::AdditivePoseSettings& a_rSettings) const { DrawAdditivePoseSettings(pModel, a_rSettings, rIsNodeChanged); }
					void operator()(Anim::LowerBodyTurnSettings& a_rSettings) const { DrawLowerBodyTurnSettings(pModel, a_rSettings, rIsNodeChanged); }
					void operator()(Anim::FixedPoseSettings& a_rSettings) const { DrawFixedPoseSettings(animator, pModel, a_rSettings, rIsNodeChanged); }
				};
				std::visit(Visitor{ a_rAnimator, _pModel, _isNodeChanged }, _modifier.settings);

				ImGui::TreePop();
			}

			if (_moveFrom >= 0)
			{
				std::swap(_modifiers[static_cast<size_t>(_moveFrom)], _modifiers[static_cast<size_t>(_moveTo)]);
				_isStructureChanged = true;
			}
			if (_remove >= 0)
			{
				_modifiers.erase(_modifiers.begin() + _remove);
				_isStructureChanged = true;
			}

			// 追加 : 種類を選んで足す
			static int s_newType = 0;
			const char* const TYPE_NAMES[] = { "AdditivePose", "LowerBodyTurn", "FixedPose" };
			Engine::EditorField::Combo("New Type", s_newType, TYPE_NAMES);
			Engine::EditorField::SameLine();
			if (Engine::EditorField::CreateButton("Add Modifier"))
			{
				Anim::PoseModifier _modifier;
				_modifier.name = TYPE_NAMES[s_newType];
				switch (s_newType)
				{
				case 0: _modifier.settings = Anim::AdditivePoseSettings{}; break;
				case 1: _modifier.settings = Anim::LowerBodyTurnSettings{}; break;
				default: _modifier.settings = Anim::FixedPoseSettings{}; break;
				}
				_modifiers.push_back(std::move(_modifier));
				_isStructureChanged = true;
			}

			// 並びや数が変わったら、再生中のインスタンスの状態を作り直す。ノードを変えたら番号を引き直す
			if (_isStructureChanged || _isNodeChanged)
			{
				a_rAnimator.ResolvePoseModifierNodes(*a_services.pResourceManager);
			}
			if (_isStructureChanged)
			{
				a_rAnimator.RebuildReferences();
			}
		}

		//----------------------------------------------------------------------------------
		// レイヤー
		//----------------------------------------------------------------------------------

		/// <summary>レイヤーの一覧(選択・並べ替え・追加・削除)</summary>
		/// <param name="a_rAnimator">アニメーター</param>
		/// <param name="a_rState">エディターの状態</param>
		void DrawLayerList(Anim::Animator& a_rAnimator, EditorState& a_rState)
		{
			if (!Engine::EditorField::CollapsingHeader("Layers", true)) return;

			Engine::EditorField::HelpText("Top is applied first. Lower layers are composited over it.");

			int _moveFrom = -1;
			int _moveTo = -1;
			int _remove = -1;
			const size_t _count = a_rAnimator.GetLayerCount();
			for (size_t _i = 0; _i < _count; ++_i)
			{
				const Anim::AnimatorLayer* _pLayer = a_rAnimator.GetLayer(_i);
				Engine::EditorField::IDScope _id(static_cast<int>(_i));

				if (Engine::EditorField::SmallButton("^") && _i > 0) { _moveFrom = static_cast<int>(_i); _moveTo = static_cast<int>(_i) - 1; }
				Engine::EditorField::SameLine();
				if (Engine::EditorField::SmallButton("v") && _i + 1 < _count) { _moveFrom = static_cast<int>(_i); _moveTo = static_cast<int>(_i) + 1; }
				Engine::EditorField::SameLine();
				if (Engine::EditorField::DeleteSmallButton("x")) _remove = static_cast<int>(_i);
				Engine::EditorField::SameLine();

				const std::string _label = std::to_string(_i) + " : " + _pLayer->GetName()
					+ "  [" + std::string(magic_enum::enum_name(_pLayer->GetKind())) + " / " + std::string(magic_enum::enum_name(_pLayer->GetBlend())) + "]";
				if (Engine::EditorField::Selectable(_label.c_str(), a_rState.selectedLayer == _i))
				{
					a_rState.selectedLayer = _i;
				}
			}

			if (_moveFrom >= 0)
			{
				a_rAnimator.MoveLayer(static_cast<size_t>(_moveFrom), static_cast<size_t>(_moveTo));
				if (a_rState.selectedLayer == static_cast<size_t>(_moveFrom)) a_rState.selectedLayer = static_cast<size_t>(_moveTo);
			}
			if (_remove >= 0)
			{
				a_rState.views.erase(a_rAnimator.GetLayer(static_cast<size_t>(_remove)));
				a_rAnimator.RemoveLayer(static_cast<size_t>(_remove));
			}

			static std::string s_newLayerName;
			if (Engine::EditorField::CreateButton("Add Layer")) ImGui::OpenPopup("AddLayerPopup");
			if (NamePopup("AddLayerPopup", s_newLayerName))
			{
				a_rAnimator.AddLayer(s_newLayerName);
				a_rState.selectedLayer = a_rAnimator.GetLayerCount() - 1;
				s_newLayerName.clear();
			}

			if (a_rState.selectedLayer >= a_rAnimator.GetLayerCount())
			{
				a_rState.selectedLayer = a_rAnimator.GetLayerCount() > 0 ? a_rAnimator.GetLayerCount() - 1 : 0;
			}
		}

		/// <summary>選んだレイヤーの設定(名前・中身の種類・重ね方・重み・ボーンレイヤー・単発のクリップ)</summary>
		/// <param name="a_services">エンジンのサービス</param>
		/// <param name="a_rAnimator">アニメーター</param>
		/// <param name="a_rLayer">レイヤー</param>
		void DrawLayerSettings(const Engine::EngineServices& a_services, Anim::Animator& a_rAnimator, Anim::AnimatorLayer& a_rLayer)
		{
			Engine::EditorField::Header("Layer Settings");

			std::string _name = a_rLayer.GetName();
			if (Engine::EditorField::Field("Name", _name)) a_rLayer.SetName(_name);

			Anim::ELayerKind _kind = a_rLayer.GetKind();
			if (Engine::EditorField::Field("Kind", _kind))
			{
				a_rLayer.SetKind(_kind);
				a_rAnimator.RebuildReferences();	// 再生中のインスタンスを作り直す
			}

			Anim::ELayerBlend _blend = a_rLayer.GetBlend();
			if (Engine::EditorField::Field("Blend", _blend)) a_rLayer.SetBlend(_blend);

			float _weight = a_rLayer.GetWeight();
			if (Engine::EditorField::Slider("Weight", _weight, 0.0f, 1.0f, "%.2f")) a_rLayer.SetWeight(_weight);

			UINT _weightParam = a_rLayer.GetWeightParamHash();
			if (ParamCombo("Weight Param", a_rAnimator, _weightParam, [](Anim::EParamType a_type) { return a_type == Anim::EParamType::Float; }, true))
			{
				a_rLayer.SetWeightParamHash(_weightParam);
			}

			// ボーンレイヤー : モデルが持つものから選ぶ(0 は全身)
			const Resource::Model* _pModel = GetModel(a_services, a_rAnimator);
			UINT _maskHash = a_rLayer.GetBoneMaskHash();
			if (Engine::EditorField::ModelBoneMaskField("Bone Layer", _pModel, _maskHash))
			{
				const Resource::BoneMask* _pMask = (_pModel && _maskHash != 0) ? _pModel->FindBoneMask(_maskHash) : nullptr;
				a_rLayer.SetBoneMask(_pMask ? _pMask->name : std::string());
			}

			// 単発のクリップ
			if (a_rLayer.GetKind() == Anim::ELayerKind::OneShot)
			{
				Engine::EditorField::Header("One Shot");
				Anim::OneShotClip& _clip = a_rLayer.RefOneShot();
				if (_pModel)
				{
					Engine::EditorField::ModelAnimationField(a_services, "Animation", _pModel, _clip.animHandle);
				}
				ParamCombo("Trigger", a_rAnimator, _clip.triggerParamHash,
					[](Anim::EParamType a_type) { return a_type == Anim::EParamType::Trigger || a_type == Anim::EParamType::Bool; }, true);
				Engine::EditorField::Field("Speed", _clip.speed, 0.01f);
				Engine::EditorField::Field("Fade In", _clip.fadeInTime, 0.01f, 0.0f);
				Engine::EditorField::Field("Fade Out", _clip.fadeOutTime, 0.01f, 0.0f);
			}
		}

		//----------------------------------------------------------------------------------
		// グラフ
		//----------------------------------------------------------------------------------

		/// <summary>ノード1つを描く(タイトル・ピン・クリップの設定・開始にする・削除)</summary>
		/// <param name="a_services">エンジンのサービス</param>
		/// <param name="a_pModel">参照モデル</param>
		/// <param name="a_rGraph">グラフ</param>
		/// <param name="a_rNode">ノード</param>
		/// <param name="a_nodeID">ノードの ImNodes の ID</param>
		/// <param name="a_rRemoveGUID">削除が押されたらここへ GUID を書く</param>
		void DrawNode(const Engine::EngineServices& a_services, const Resource::Model* a_pModel, Anim::AnimatorGraph& a_rGraph, Anim::AnimatorNode& a_rNode, int a_nodeID, Core::GUID& a_rRemoveGUID)
		{
			const bool _isStart = (a_rGraph.GetStartNodeGUID() == a_rNode.guid);

			ImNodes::BeginNode(a_nodeID);
			EditorHelper::DrawNodeTitleBar(_isStart ? (a_rNode.name + "  (Start)") : a_rNode.name);

			ImNodes::BeginInputAttribute(a_nodeID + 1);
			Engine::EditorField::Text("In");
			ImNodes::EndInputAttribute();

			ImNodes::BeginOutputAttribute(a_nodeID + 2);
			Engine::EditorField::Text("Out");
			ImNodes::EndOutputAttribute();

			{
				Engine::EditorField::ItemWidthScope _itemWidth(130.0f);
				if (a_pModel)
				{
					Engine::EditorField::ModelAnimationField(a_services, "Animation", a_pModel, a_rNode.animHandle);
				}
				Engine::EditorField::Field("Speed", a_rNode.speed, 0.01f);
				Engine::EditorField::Field("Loop", a_rNode.isLoop);
				Engine::EditorField::Field("Additive", a_rNode.additiveWeight, 0.01f, 0.0f, 1.0f);
			}

			if (!_isStart && Engine::EditorField::SmallButton("Set Start"))
			{
				a_rGraph.SetStartNode(a_rNode.guid);
			}
			if (Engine::EditorField::DeleteSmallButton("Delete Node"))
			{
				a_rRemoveGUID = a_rNode.guid;
			}

			ImNodes::EndNode();
		}

		/// <summary>矢印の編集ポップアップ(ブレンド・終了時間・優先度・条件)</summary>
		/// <param name="a_rAnimator">アニメーター</param>
		/// <param name="a_rGraph">グラフ</param>
		/// <param name="a_rState">エディターの状態(編集中の矢印)</param>
		void DrawArrowPopup(Anim::Animator& a_rAnimator, Anim::AnimatorGraph& a_rGraph, EditorState& a_rState)
		{
			if (!ImGui::BeginPopup("EditArrowPopup")) return;

			Anim::AnimatorNode* _pSrc = a_rGraph.RefNode(a_rGraph.FindNodeIndex(a_rState.editingSrcGUID));
			if (!_pSrc || a_rState.editingArrowIndex >= _pSrc->outArrows.size())
			{
				ImGui::CloseCurrentPopup();
				ImGui::EndPopup();
				return;
			}

			Anim::TransitionArrow& _arrow = _pSrc->outArrows[a_rState.editingArrowIndex];
			const Anim::AnimatorNode* _pDst = a_rGraph.GetNode(_arrow.dstNodeIndex);
			Engine::EditorField::Value("Arrow", "%s -> %s  (priority %zu / %zu)", _pSrc->name.c_str(), _pDst ? _pDst->name.c_str() : "?", a_rState.editingArrowIndex + 1, _pSrc->outArrows.size());

			// 優先度 : 並びの前ほど先に見る
			if (Engine::EditorField::SmallButton("Priority Up") && a_rState.editingArrowIndex > 0)
			{
				a_rGraph.MoveArrow(_pSrc->guid, a_rState.editingArrowIndex, a_rState.editingArrowIndex - 1);
				--a_rState.editingArrowIndex;
				ImGui::EndPopup();
				return;
			}
			Engine::EditorField::SameLine();
			if (Engine::EditorField::SmallButton("Priority Down") && a_rState.editingArrowIndex + 1 < _pSrc->outArrows.size())
			{
				a_rGraph.MoveArrow(_pSrc->guid, a_rState.editingArrowIndex, a_rState.editingArrowIndex + 1);
				++a_rState.editingArrowIndex;
				ImGui::EndPopup();
				return;
			}
			Engine::EditorField::SameLine();
			if (Engine::EditorField::DeleteSmallButton("Delete Arrow"))
			{
				a_rGraph.RemoveArrow(_pSrc->guid, a_rState.editingArrowIndex);
				ImGui::CloseCurrentPopup();
				ImGui::EndPopup();
				return;
			}
			Engine::EditorField::Line();

			Engine::EditorField::Field("Blend Duration", _arrow.blendDuration, 0.01f, 0.0f);
			Engine::EditorField::Field("Has Exit Time", _arrow.hasExitTime);
			if (_arrow.hasExitTime)
			{
				Engine::EditorField::Field("Exit Time", _arrow.exitTime, 0.01f, 0.0f);
				Engine::EditorField::HelpText("1 = one loop of the source clip. No conditions = transition only by exit time.");
			}
			Engine::EditorField::Line();

			// 条件
			bool _isParamChanged = false;
			int _removeCondition = -1;
			for (size_t _c = 0; _c < _arrow.conditions.size(); ++_c)
			{
				Anim::TransitionCondition& _condition = _arrow.conditions[_c];
				Engine::EditorField::IDScope _id(static_cast<int>(_c));

				if (Engine::EditorField::DeleteSmallButton("x")) _removeCondition = static_cast<int>(_c);
				Engine::EditorField::SameLine();
				Engine::EditorField::ItemWidthScope _itemWidth(140.0f);
				_isParamChanged |= ParamCombo("##Param", a_rAnimator, _condition.paramHash, [](Anim::EParamType) { return true; }, false);
				Engine::EditorField::SameLine();
				Engine::EditorField::Field("##Op", _condition.op);

				const uint32_t _paramIndex = Anim::FindParamIndex(a_rAnimator.GetParams(), _condition.paramHash);
				if (_paramIndex != Anim::ANIMATOR_INVALID_INDEX)
				{
					const Anim::EParamType _type = a_rAnimator.GetParams()[_paramIndex].type;
					if (_type == Anim::EParamType::Float)
					{
						Engine::EditorField::SameLine();
						Engine::EditorField::Field("##ThresholdF", _condition.thresholdFloat, 0.01f);
					}
					else if (_type == Anim::EParamType::Int)
					{
						Engine::EditorField::SameLine();
						Engine::EditorField::Field("##ThresholdI", _condition.thresholdInt);
					}
				}
			}
			if (_removeCondition >= 0)
			{
				_arrow.conditions.erase(_arrow.conditions.begin() + _removeCondition);
			}
			if (Engine::EditorField::CreateButton("Add Condition"))
			{
				_arrow.conditions.emplace_back();
				_isParamChanged = true;
			}

			// 条件が指すパラメーターの番号だけ作り直す(インスタンスは作り直さない)
			if (_isParamChanged) a_rAnimator.ResolveParamIndices();

			ImGui::EndPopup();
		}

		/// <summary>
		/// 選んだレイヤーのグラフ(ノードの追加・開始ノード・ImNodes のノードエディター)
		/// </summary>
		/// <param name="a_services">エンジンのサービス</param>
		/// <param name="a_rAnimator">アニメーター</param>
		/// <param name="a_rLayer">レイヤー</param>
		/// <param name="a_rState">エディターの状態</param>
		void DrawGraph(const Engine::EngineServices& a_services, Anim::Animator& a_rAnimator, Anim::AnimatorLayer& a_rLayer, EditorState& a_rState)
		{
			Engine::EditorField::Header("Graph");
			Anim::AnimatorGraph& _graph = a_rLayer.RefGraph();

			// ノードの追加
			static std::string s_newNodeName;
			if (Engine::EditorField::CreateButton("Add Node")) ImGui::OpenPopup("AddNodePopup");
			bool _isStructureChanged = false;
			if (NamePopup("AddNodePopup", s_newNodeName))
			{
				_graph.AddNode(s_newNodeName);
				s_newNodeName.clear();
				_isStructureChanged = true;
			}
			Engine::EditorField::SameLine();
			Engine::EditorField::HelpText("Drag Out -> In to add an arrow. Double-click an arrow to edit. Delete key removes the selection.");

			// ノードエディター
			auto& _upView = a_rState.views[&a_rLayer];
			if (!_upView) _upView = std::make_unique<GraphView>();
			GraphView& _view = *_upView;
			if (!_view.pContext) _view.pContext = ImNodes::EditorContextCreate();
			ImNodes::EditorContextSet(_view.pContext);

			if (_view.isApplyPositions)
			{
				for (const auto& _node : _graph.GetNodes())
				{
					ImNodes::SetNodeEditorSpacePos(_view.RequestNodeID(_node.guid), ImVec2(_node.editorPos.x, _node.editorPos.y));
				}
				_view.isApplyPositions = false;
			}

			const Resource::Model* _pModel = GetModel(a_services, a_rAnimator);
			Core::GUID _removeNodeGUID = {};

			ImGui::BeginChild("GraphRegion", ImVec2(0.0f, GRAPH_HEIGHT), true);
			ImNodes::BeginNodeEditor();

			for (uint32_t _i = 0; _i < _graph.GetNodeCount(); ++_i)
			{
				Anim::AnimatorNode* _pNode = _graph.RefNode(_i);
				DrawNode(a_services, _pModel, _graph, *_pNode, _view.RequestNodeID(_pNode->guid), _removeNodeGUID);
			}

			// 矢印 : 毎フレーム ID を振り直して、(遷移元, 矢印の番号)と対応させる
			_view.links.clear();
			for (const auto& _node : _graph.GetNodes())
			{
				const int _srcID = _view.RequestNodeID(_node.guid);
				for (size_t _a = 0; _a < _node.outArrows.size(); ++_a)
				{
					const Anim::AnimatorNode* _pDst = _graph.GetNode(_node.outArrows[_a].dstNodeIndex);
					if (!_pDst) continue;

					const int _linkID = LINK_ID_BASE + static_cast<int>(_view.links.size());
					_view.links.push_back({ _node.guid, _a });
					ImNodes::Link(_linkID, _srcID + 2, _view.RequestNodeID(_pDst->guid) + 1);
				}
			}

			ImNodes::MiniMap(0.2f, ImNodesMiniMapLocation_BottomRight);
			ImNodes::EndNodeEditor();
			ImGui::EndChild();

			// 今の位置をノードへ書き戻す(保存はこの値を書く)
			for (uint32_t _i = 0; _i < _graph.GetNodeCount(); ++_i)
			{
				Anim::AnimatorNode* _pNode = _graph.RefNode(_i);
				const ImVec2 _pos = ImNodes::GetNodeEditorSpacePos(_view.RequestNodeID(_pNode->guid));
				_pNode->editorPos = Math::Vector2(_pos.x, _pos.y);
			}

			// ピンの ID → ノードの GUID
			auto _FindNodeByPin = [&](int a_pinID, int a_offset) -> Core::GUID
				{
					for (const auto& _node : _graph.GetNodes())
					{
						if (_view.RequestNodeID(_node.guid) + a_offset == a_pinID) return _node.guid;
					}
					return {};
				};

			// 矢印の追加 : Out → In
			int _startAttr = 0;
			int _endAttr = 0;
			if (ImNodes::IsLinkCreated(&_startAttr, &_endAttr))
			{
				Core::GUID _src = _FindNodeByPin(_startAttr, 2);
				Core::GUID _dst = _FindNodeByPin(_endAttr, 1);
				if (!_src.IsValid() || !_dst.IsValid())
				{
					_src = _FindNodeByPin(_endAttr, 2);
					_dst = _FindNodeByPin(_startAttr, 1);
				}
				if (_src.IsValid() && _dst.IsValid()) _graph.AddArrow(_src, _dst);
			}

			// 矢印のダブルクリックで編集
			int _hoveredLink = 0;
			if (ImNodes::IsLinkHovered(&_hoveredLink) && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
			{
				const int _linkIndex = _hoveredLink - LINK_ID_BASE;
				if (_linkIndex >= 0 && static_cast<size_t>(_linkIndex) < _view.links.size())
				{
					a_rState.editingSrcGUID = _view.links[_linkIndex].srcGUID;
					a_rState.editingArrowIndex = _view.links[_linkIndex].arrowIndex;
					ImGui::OpenPopup("EditArrowPopup");
				}
			}
			DrawArrowPopup(a_rAnimator, _graph, a_rState);

			// Delete キーで選んでいる矢印・ノードを消す
			if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::IsKeyPressed(ImGuiKey_Delete, false))
			{
				const int _linkCount = ImNodes::NumSelectedLinks();
				if (_linkCount > 0)
				{
					std::vector<int> _ids(static_cast<size_t>(_linkCount));
					ImNodes::GetSelectedLinks(_ids.data());

					// 同じ遷移元の矢印は後ろから消す(前を消すと番号がずれる)
					std::vector<GraphView::LinkRef> _refs;
					for (int _id : _ids)
					{
						const int _index = _id - LINK_ID_BASE;
						if (_index >= 0 && static_cast<size_t>(_index) < _view.links.size()) _refs.push_back(_view.links[_index]);
					}
					std::sort(_refs.begin(), _refs.end(), [](const auto& a_left, const auto& a_right) { return a_left.arrowIndex > a_right.arrowIndex; });
					for (const auto& _ref : _refs) _graph.RemoveArrow(_ref.srcGUID, _ref.arrowIndex);
					ImNodes::ClearLinkSelection();
				}

				const int _nodeCount = ImNodes::NumSelectedNodes();
				if (_nodeCount > 0)
				{
					std::vector<int> _ids(static_cast<size_t>(_nodeCount));
					ImNodes::GetSelectedNodes(_ids.data());
					for (int _id : _ids)
					{
						for (const auto& [_guid, _nodeID] : _view.nodeIDs)
						{
							if (_nodeID != _id) continue;
							_graph.RemoveNode(_guid);
							_isStructureChanged = true;
							break;
						}
					}
					ImNodes::ClearNodeSelection();
				}
			}

			if (_removeNodeGUID.IsValid())
			{
				_graph.RemoveNode(_removeNodeGUID);
				_isStructureChanged = true;
			}

			// ノードが増減したら番号が変わるので、再生中のインスタンスを作り直す
			if (_isStructureChanged)
			{
				a_rAnimator.RebuildReferences();
				_view.isApplyPositions = true;
			}
		}
	}

	//-----------------------------------------------------------------------------------------
	// レイヤーを持つアニメーターの編集
	//-----------------------------------------------------------------------------------------
	void AnimatorEdit(
		EditorContext& a_editContext,
		Graphics::Animation::Animator* a_pAnimator,
		const Handle<Graphics::Animation::Animator>& a_handle)
	{
		if (!a_pAnimator || !a_editContext.pServices) return;

		const Engine::EngineServices& _services = *a_editContext.pServices;
		EditorState& _state = RefEditorState(a_handle, *a_pAnimator);

		Engine::EditorField::IDScope _id(static_cast<const void*>(a_pAnimator));

		Engine::EditorField::Value("Name", "%s", a_pAnimator->GetName().c_str());
		Engine::EditorField::Value("Layers", "%zu", a_pAnimator->GetLayerCount());
		DrawSave(_services, *a_pAnimator, a_handle);
		Engine::EditorField::Line();

		DrawModel(_services, *a_pAnimator);
		Engine::EditorField::Line();

		DrawParams(*a_pAnimator);
		Engine::EditorField::Line();

		DrawInputs(*a_pAnimator);
		Engine::EditorField::Line();

		DrawPoseModifiers(_services, *a_pAnimator);
		Engine::EditorField::Line();

		DrawLayerList(*a_pAnimator, _state);

		Anim::AnimatorLayer* _pLayer = a_pAnimator->RefLayer(_state.selectedLayer);
		if (!_pLayer) return;

		Engine::EditorField::Line();
		DrawLayerSettings(_services, *a_pAnimator, *_pLayer);

		if (_pLayer->GetKind() == Anim::ELayerKind::StateGraph)
		{
			Engine::EditorField::Line();
			DrawGraph(_services, *a_pAnimator, *_pLayer, _state);
		}
	}
}
