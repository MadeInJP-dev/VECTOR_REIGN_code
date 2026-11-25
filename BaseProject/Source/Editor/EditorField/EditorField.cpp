#include "Engine/EditorField/EditorField.h"
#include "Editor/Helper/EditorHelper.h"
#include "EditorFieldInternal.h"

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"

#include "Engine/Resource/Data/Model/Model.h"
#include "Engine/Resource/Data/Texture/Texture.h"
#include "Engine/Resource/Data/Model/Animation/Animation.h"

namespace Engine::EditorField
{
	// 実装はエディターの部品(検索欄など)を使う
	using namespace ::Editor;

	using namespace Internal;

	//======================================================================================
	// 文字
	//======================================================================================
	void Text(const char* a_fmt, ...)
	{
		va_list _args;
		va_start(_args, a_fmt);
		ImGui::TextV(a_fmt, _args);
		va_end(_args);
	}

	void Value(const char* a_label, const char* a_fmt, ...)
	{
		Row _row(a_label);

		va_list _args;
		va_start(_args, a_fmt);
		ImGui::TextV(a_fmt, _args);
		va_end(_args);
	}

	void HelpText(const char* a_fmt, ...)
	{
		va_list _args;
		va_start(_args, a_fmt);
		TextWrappedColoredV(ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled), a_fmt, _args);
		va_end(_args);
	}

	void Tooltip(const char* a_fmt, ...)
	{
		if (!IsLastItemHovered()) return;

		va_list _args;
		va_start(_args, a_fmt);
		ImGui::SetTooltipV(a_fmt, _args);
		va_end(_args);
	}

	void WarningText(const char* a_fmt, ...)
	{
		va_list _args;
		va_start(_args, a_fmt);
		TextWrappedColoredV(WARNING_COLOR, a_fmt, _args);
		va_end(_args);
	}

	void ErrorText(const char* a_fmt, ...)
	{
		va_list _args;
		va_start(_args, a_fmt);
		TextWrappedColoredV(ERROR_COLOR, a_fmt, _args);
		va_end(_args);
	}

	void BulletText(const char* a_fmt, ...)
	{
		va_list _args;
		va_start(_args, a_fmt);
		ImGui::BulletTextV(a_fmt, _args);
		va_end(_args);
	}

	//======================================================================================
	// 見出し・区切り・配置
	//======================================================================================
	void Header(const char* a_label)
	{
		// 窓の先頭でなければ、上のまとまりとの間を空ける
		if (ImGui::GetCursorPosY() > ImGui::GetCursorStartPos().y)
		{
			ImGui::Spacing();
		}
		ImGui::SeparatorText(DisplayLabel(a_label).c_str());
	}

	void Line()
	{
		ImGui::Spacing();
		ImGui::Separator();
		ImGui::Spacing();
	}

	void SameLine()
	{
		ImGui::SameLine();
	}

	void SetNextItemWidth(float a_width)
	{
		s_nextItemWidth = a_width;
		s_hasNextItemWidth = true;
		ImGui::SetNextItemWidth(a_width);
	}

	//======================================================================================
	// 値の変更
	//======================================================================================
	bool Field(const char* a_label, bool& a_value)
	{
		Row _row(a_label);
		return ImGui::Checkbox(_row.ID(), &a_value);
	}

	bool Field(const char* a_label, int& a_value, float a_speed, int a_min, int a_max)
	{
		Row _row(a_label);
		return ImGui::DragInt(_row.ID(), &a_value, a_speed, a_min, a_max);
	}

	bool Field(const char* a_label, int (&a_values)[2], float a_speed, int a_min, int a_max)
	{
		Row _row(a_label);
		return ImGui::DragInt2(_row.ID(), a_values, a_speed, a_min, a_max);
	}

	bool Field(const char* a_label, uint32_t& a_value)
	{
		Row _row(a_label);
		return ImGui::InputScalar(_row.ID(), ImGuiDataType_U32, &a_value);
	}

	bool Field(const char* a_label, uint64_t& a_value)
	{
		Row _row(a_label);
		return ImGui::InputScalar(_row.ID(), ImGuiDataType_U64, &a_value);
	}

	bool Field(const char* a_label, float& a_value, float a_speed, float a_min, float a_max, const char* a_format)
	{
		Row _row(a_label);
		return ImGui::DragFloat(_row.ID(), &a_value, a_speed, a_min, a_max, FloatFormat(a_format));
	}

	bool Field(const char* a_label, Math::Vector2& a_value, float a_speed, float a_min, float a_max, const char* a_format)
	{
		Row _row(a_label);
		return ImGui::DragFloat2(_row.ID(), &a_value.x, a_speed, a_min, a_max, FloatFormat(a_format));
	}

	bool Field(const char* a_label, Math::Vector3& a_value, float a_speed, float a_min, float a_max, const char* a_format)
	{
		Row _row(a_label);
		return ImGui::DragFloat3(_row.ID(), &a_value.x, a_speed, a_min, a_max, FloatFormat(a_format));
	}

	//--------------------------------------------------------------------------------------
	// 回転 : 度数法のオイラー角として編集する
	//--------------------------------------------------------------------------------------
	bool Field(const char* a_label, Math::Quaternion& a_value)
	{
		const Math::Vector3 _rotRad = a_value.ToEuler();

		// Degreeへ変換
		Math::Vector3 _rotDeg = {
			DirectX::XMConvertToDegrees(_rotRad.x),
			DirectX::XMConvertToDegrees(_rotRad.y),
			DirectX::XMConvertToDegrees(_rotRad.z)
		};

		if (!Field(a_label, _rotDeg, 0.5f)) return false;

		// Euler(Degree) → Quaternion
		const Math::Quaternion _newQuat =
			Math::Quaternion::CreateFromYawPitchRoll(
				DirectX::XMConvertToRadians(_rotDeg.y),	// Yaw
				DirectX::XMConvertToRadians(_rotDeg.x),	// Pitch
				DirectX::XMConvertToRadians(_rotDeg.z)	// Roll
			);

		a_value = { _newQuat.x, _newQuat.y, _newQuat.z, _newQuat.w };
		return true;
	}

	//--------------------------------------------------------------------------------------
	// 色(RGBA) : ピッカーは 0..1 しか触れないので、1 を超える値のために数値のドラッグも出す
	//--------------------------------------------------------------------------------------
	bool Field(const char* a_label, Math::Color& a_value)
	{
		bool _isChange = false;

		constexpr ImGuiColorEditFlags FLAGS =
			ImGuiColorEditFlags_Float |
			ImGuiColorEditFlags_HDR |
			ImGuiColorEditFlags_AlphaBar |
			ImGuiColorEditFlags_AlphaPreviewHalf;

		{
			Row _row(a_label);
			_isChange |= ImGui::ColorEdit4(_row.ID(), a_value.Data(), FLAGS);
		}

		// 数値は2行目、値の列に揃えて出す
		ImGui::PushID(a_label);
		if (!IsHiddenLabel(a_label)) BeginValueColumn();
		_isChange |= ImGui::DragFloat4("##ColorValue", a_value.Data(), 0.01f, 0.0f, 0.0f, "%.2f");
		ImGui::PopID();

		return _isChange;
	}

	//--------------------------------------------------------------------------------------
	// 行列
	//--------------------------------------------------------------------------------------
	namespace
	{
		// 行列の成分をそのまま並べる
		bool DrawMatrixRaw(Math::Matrix& a_mat)
		{
			float* _m = reinterpret_cast<float*>(a_mat.m);

			bool _isEdit = false;

			static const char* const ROW_LABELS[] = { "M0", "M1", "M2", "M3" };
			for (int _row = 0; _row < 4; ++_row)
			{
				Row _line(ROW_LABELS[_row]);
				_isEdit |= ImGui::DragFloat4(_line.ID(), &_m[_row * 4], 0.01f, -FLT_MAX, FLT_MAX, "%.3f");
			}

			return _isEdit;
		}

		// 行列を位置・回転・スケールに分解して表示する
		// 編集されたら分解した値から組み直して書き戻す
		bool DrawMatrixPosRotScale(Math::Matrix& a_mat)
		{
			// 行列の分解
			Math::Vector3 _scale = {};
			Math::Quaternion _rotQuat = {};
			Math::Vector3 _pos = {};
			if (!a_mat.Decompose(_scale, _rotQuat, _pos))
			{
				ErrorText("Matrix Decompose Failed");
				return false;
			}

			// クォータニオンをEulerに直してDegreeへ変換
			Math::Vector3 _rotRad = _rotQuat.ToEuler();
			Math::Vector3 _rotDeg = {
				DirectX::XMConvertToDegrees(_rotRad.x),
				DirectX::XMConvertToDegrees(_rotRad.y),
				DirectX::XMConvertToDegrees(_rotRad.z)
			};

			bool _isEdit = false;
			_isEdit |= Field("Position", _pos, 0.1f);
			_isEdit |= Field("Rotation", _rotDeg, 0.5f);
			_isEdit |= Field("Scale", _scale, 0.1f);

			// 触られたときだけ組み直す(毎フレーム分解->合成すると誤差が乗るため)
			if (_isEdit)
			{
				Math::Quaternion _newQuat =
					Math::Quaternion::CreateFromYawPitchRoll(
						DirectX::XMConvertToRadians(_rotDeg.y),	// Yaw
						DirectX::XMConvertToRadians(_rotDeg.x),	// Pitch
						DirectX::XMConvertToRadians(_rotDeg.z)	// Roll
					);

				a_mat = Math::Matrix::CreateTRS(_pos, _newQuat, _scale);
			}

			return _isEdit;
		}
	}

	bool Field(const char* a_label, Math::Matrix& a_value, EMatrixViewMode a_defaultMode)
	{
		bool _isEdit = false;

		ImGui::PushID(a_label);

		if (ImGui::TreeNodeEx(DisplayID(a_label).Get(), ImGuiTreeNodeFlags_DefaultOpen))
		{
			// 表示形式はImGuiの状態ストレージにラベル単位で覚えさせる
			ImGuiStorage* _pStorage = ImGui::GetStateStorage();
			const ImGuiID _key = ImGui::GetID("MatrixViewMode");

			auto _mode = static_cast<EMatrixViewMode>(
				_pStorage->GetInt(_key, static_cast<int>(a_defaultMode)));

			// 表示形式の切り替え
			if (Field("View Mode", _mode))
			{
				_pStorage->SetInt(_key, static_cast<int>(_mode));
			}

			switch (_mode)
			{
			case EMatrixViewMode::PosRotScale:
				_isEdit = DrawMatrixPosRotScale(a_value);
				break;

			case EMatrixViewMode::Raw:
			default:
				_isEdit = DrawMatrixRaw(a_value);
				break;
			}

			ImGui::TreePop();
		}

		ImGui::PopID();

		return _isEdit;
	}

	//--------------------------------------------------------------------------------------
	// 文字列
	//--------------------------------------------------------------------------------------
	bool Field(const char* a_label, std::string& a_value)
	{
		Row _row(a_label);
		return ImGui::InputText(_row.ID(), &a_value);
	}

	bool Field(const char* a_label, char* a_buff, size_t a_buffSize)
	{
		Row _row(a_label);
		return ImGui::InputText(_row.ID(), a_buff, a_buffSize);
	}

	bool MultilineField(const char* a_label, std::string& a_value)
	{
		Row _row(a_label);
		return ImGui::InputTextMultiline(_row.ID(), &a_value, ImVec2(_row.ValueWidth(), 0.0f));
	}

	bool ConfirmField(const char* a_label, std::string& a_value)
	{
		Row _row(a_label);
		return ImGui::InputText(_row.ID(), &a_value, ImGuiInputTextFlags_EnterReturnsTrue);
	}

	//--------------------------------------------------------------------------------------
	// そのほかの数値
	//--------------------------------------------------------------------------------------
	bool Slider(const char* a_label, float& a_value, float a_min, float a_max, const char* a_format)
	{
		Row _row(a_label);
		return ImGui::SliderFloat(_row.ID(), &a_value, a_min, a_max, FloatFormat(a_format));
	}

	bool RangeField(const char* a_label, float& a_min, float& a_max, float a_speed, float a_lowerLimit, float a_upperLimit)
	{
		Row _row(a_label);
		return ImGui::DragFloatRange2(_row.ID(), &a_min, &a_max, a_speed, a_lowerLimit, a_upperLimit);
	}

	//--------------------------------------------------------------------------------------
	// 色見本
	//--------------------------------------------------------------------------------------
	bool ColorField(const char* a_label, Math::Color& a_value, bool a_isAlpha)
	{
		Row _row(a_label);

		// アルファなしのときは RGB の3つだけを書き戻す(アルファは触らない)
		return a_isAlpha
			? ImGui::ColorEdit4(_row.ID(), a_value.Data())
			: ImGui::ColorEdit3(_row.ID(), a_value.Data());
	}

	bool ColorField(const char* a_label, Math::Vector3& a_rgb)
	{
		Row _row(a_label);
		return ImGui::ColorEdit3(_row.ID(), &a_rgb.x);
	}

	bool Combo(const char* a_label, int& a_index, const char* const a_items[], int a_count)
	{
		Row _row(a_label);
		return ImGui::Combo(_row.ID(), &a_index, a_items, a_count);
	}

	bool IsItemEditFinished()
	{
		return ImGui::IsItemDeactivatedAfterEdit();
	}

	//--------------------------------------------------------------------------------------
	// Enum
	//--------------------------------------------------------------------------------------
	bool Internal::EnumCombo(const char* a_label, size_t& a_index, std::span<const std::string_view> a_names)
	{
		// magic_enum の名前は終端付きの静的文字列なので data() をそのまま渡せる
		const char* _preview = (a_index < a_names.size()) ? a_names[a_index].data() : "";

		bool _isChange = false;

		if (ComboScope _combo{ a_label, _preview })
		{
			for (size_t _i = 0; _i < a_names.size(); ++_i)
			{
				const bool _isSelect = (_i == a_index);

				if (ImGui::Selectable(a_names[_i].data(), _isSelect))
				{
					a_index = _i;
					_isChange = true;
				}

				if (_isSelect)
				{
					ImGui::SetItemDefaultFocus();
				}
			}
		}

		return _isChange;
	}

	bool Internal::FlagsCombo(const char* a_label, uint64_t& a_raw,
		std::span<const uint64_t> a_bits, std::span<const std::string_view> a_names)
	{
		// 立っているビットの名前を並べてプレビューにする
		std::string _preview = "None";
		if (a_raw != 0)
		{
			_preview.clear();
			for (size_t _i = 0; _i < a_bits.size(); ++_i)
			{
				if (a_bits[_i] == 0 || (a_raw & a_bits[_i]) == 0) continue;

				if (!_preview.empty()) _preview += " | ";
				_preview += a_names[_i];
			}
		}

		bool _isChange = false;

		if (ComboScope _combo{ a_label, _preview.c_str() })
		{
			for (size_t _i = 0; _i < a_bits.size(); ++_i)
			{
				// 0 の項目(None)は選ぶ意味がないので出さない
				if (a_bits[_i] == 0) continue;

				const bool _isCheck = (a_raw & a_bits[_i]) != 0;

				if (ImGui::Selectable(a_names[_i].data(), _isCheck))
				{
					a_raw = _isCheck ? (a_raw & ~a_bits[_i]) : (a_raw | a_bits[_i]);
					_isChange = true;
				}
			}
		}

		return _isChange;
	}

	//======================================================================================
	// ボタン・選択
	//======================================================================================
	bool Button(const char* a_label, const Math::Vector2& a_size)
	{
		return ImGui::Button(DisplayID(a_label).Get(), ToImVec2(a_size));
	}

	bool SmallButton(const char* a_label)
	{
		return ImGui::SmallButton(DisplayID(a_label).Get());
	}

	bool ArrowButton(const char* a_id, EArrowDir a_dir)
	{
		ImGuiDir _dir = ImGuiDir_Up;
		switch (a_dir)
		{
		case EArrowDir::Left:	_dir = ImGuiDir_Left;	break;
		case EArrowDir::Right:	_dir = ImGuiDir_Right;	break;
		case EArrowDir::Up:		_dir = ImGuiDir_Up;		break;
		case EArrowDir::Down:	_dir = ImGuiDir_Down;	break;
		}
		return ImGui::ArrowButton(a_id, _dir);
	}

	//--------------------------------------------------------------------------------------
	// 生成/削除ボタン
	//
	// 色は「通常 / ホバー / 押下」の3つを差し替える。3つとも入れないと、
	// カーソルを乗せた瞬間に既定色へ戻って別のボタンに見えてしまう。
	// 文字色は触らない(テーマ側の可読性設定をそのまま活かす)。
	//--------------------------------------------------------------------------------------
	namespace
	{
		// 生成系(緑)
		constexpr ImVec4 CREATE_COLOR         = { 0.20f, 0.52f, 0.24f, 1.0f };
		constexpr ImVec4 CREATE_HOVERED_COLOR = { 0.26f, 0.66f, 0.30f, 1.0f };
		constexpr ImVec4 CREATE_ACTIVE_COLOR  = { 0.16f, 0.44f, 0.20f, 1.0f };

		// 削除系(赤)
		constexpr ImVec4 DELETE_COLOR         = { 0.58f, 0.20f, 0.20f, 1.0f };
		constexpr ImVec4 DELETE_HOVERED_COLOR = { 0.72f, 0.26f, 0.26f, 1.0f };
		constexpr ImVec4 DELETE_ACTIVE_COLOR  = { 0.48f, 0.16f, 0.16f, 1.0f };

		void PushButtonColor(const ImVec4& a_normal, const ImVec4& a_hovered, const ImVec4& a_active)
		{
			ImGui::PushStyleColor(ImGuiCol_Button, a_normal);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, a_hovered);
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, a_active);
		}

		void PopButtonColor()
		{
			ImGui::PopStyleColor(3);
		}
	}

	bool CreateButton(const char* a_label, const Math::Vector2& a_size)
	{
		PushButtonColor(CREATE_COLOR, CREATE_HOVERED_COLOR, CREATE_ACTIVE_COLOR);
		const bool _isPressed = ImGui::Button(DisplayID(a_label).Get(), ToImVec2(a_size));
		PopButtonColor();
		return _isPressed;
	}

	bool CreateSmallButton(const char* a_label)
	{
		PushButtonColor(CREATE_COLOR, CREATE_HOVERED_COLOR, CREATE_ACTIVE_COLOR);
		const bool _isPressed = ImGui::SmallButton(DisplayID(a_label).Get());
		PopButtonColor();
		return _isPressed;
	}

	bool DeleteButton(const char* a_label, const Math::Vector2& a_size)
	{
		PushButtonColor(DELETE_COLOR, DELETE_HOVERED_COLOR, DELETE_ACTIVE_COLOR);
		const bool _isPressed = ImGui::Button(DisplayID(a_label).Get(), ToImVec2(a_size));
		PopButtonColor();
		return _isPressed;
	}

	bool DeleteSmallButton(const char* a_label)
	{
		PushButtonColor(DELETE_COLOR, DELETE_HOVERED_COLOR, DELETE_ACTIVE_COLOR);
		const bool _isPressed = ImGui::SmallButton(DisplayID(a_label).Get());
		PopButtonColor();
		return _isPressed;
	}

	bool RadioButton(const char* a_label, bool a_isActive)
	{
		return ImGui::RadioButton(DisplayID(a_label).Get(), a_isActive);
	}

	bool Selectable(const char* a_label, bool a_isSelected)
	{
		// 一覧の中身(アセット名・オブジェクト名など)なので整形しない
		return ImGui::Selectable(a_label, a_isSelected);
	}

	void SetItemDefaultFocus()
	{
		ImGui::SetItemDefaultFocus();
	}

	bool CollapsingHeader(const char* a_label, bool a_isDefaultOpen)
	{
		return ImGui::CollapsingHeader(
			DisplayID(a_label).Get(),
			a_isDefaultOpen ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None);
	}

	//======================================================================================
	// 表示
	//======================================================================================
	void ProgressBar(const char* a_label, float a_fraction, const char* a_overlay)
	{
		Row _row(a_label);
		const float _width = IsHiddenLabel(a_label) ? -FLT_MIN : _row.ValueWidth();
		ImGui::ProgressBar(a_fraction, ImVec2(_width, 0.0f), a_overlay);
	}

	Math::Vector2 Image(
		const Engine::EngineServices& a_services,
		const Handle<Resource::Texture>& a_handle,
		float a_width,
		float a_height
	)
	{
		auto& _resourceManager = *a_services.pResourceManager;

		// 読み込み中はまだ中身が空なので、SRVを引くと不正なディスクリプタを掴む
		if (!_resourceManager.IsReady(a_handle))
		{
			HelpText("Loading...");
			return { 0,0 };
		}

		auto* _pTex = _resourceManager.Ref(a_handle);
		if (!_pTex)
		{
			WarningText("Texture not found");
			return { 0,0 };
		}
		auto _gpuHandle = EditorHelper::GetImGuiTexHandle(_pTex->GetImGuiSRV());

		ImTextureID _imTex = static_cast<ImTextureID>(_gpuHandle.ptr);

		// 横幅だけを取得（縦の残り領域は無視する）
		const float _drawWidth = ImGui::GetContentRegionAvail().x;

		// 横幅に合わせて、指定の比率で高さを逆算する
		const float _aspect = a_width / a_height;
		const float _drawHeight = _drawWidth / _aspect;

		ImGui::Image(_imTex, ImVec2(_drawWidth, _drawHeight));

		// 実際に描画したサイズを返す
		return Math::Vector2(_drawWidth, _drawHeight);
	}

	//======================================================================================
	// 入力の状態
	//======================================================================================
	bool IsCtrlDown()
	{
		return ImGui::GetIO().KeyCtrl;
	}

	bool IsTextInputActive()
	{
		// WantCaptureKeyboard は NavEnableKeyboard 有効時、ImGuiウィンドウに
		// フォーカスがあるだけで常時 true になり得る(ドッキング型エディタでは
		// ほぼ常時になる)。テキスト入力中だけ true になる WantTextInput を見る
		if (ImGui::GetCurrentContext() == nullptr) return false;
		return ImGui::GetIO().WantTextInput;
	}

	//======================================================================================
	// シーンビュー上の操作
	//======================================================================================
	bool ScreenHandle(const char* a_id, const Math::Vector2& a_screenPos, float a_radius, Math::Vector2& a_outDragPos)
	{
		const ImVec2 _center = ToImVec2(a_screenPos);

		// ドラッグ操作用の透明ボタン
		ImGui::SetCursorScreenPos(ImVec2(_center.x - a_radius, _center.y - a_radius));
		ImGui::InvisibleButton(a_id, ImVec2(a_radius * 2.0f, a_radius * 2.0f));
		const bool _isActive = ImGui::IsItemActive();		// 掴まれているか
		const bool _isHovered = ImGui::IsItemHovered();		// カーソルが重なっているか

		// ハンドル描画(十字 + 円)
		ImDrawList* _pDrawList = ImGui::GetWindowDrawList();
		const ImU32 _color = _isActive ? IM_COL32(255, 200, 0, 255)
			: _isHovered ? IM_COL32(255, 255, 255, 255)
			: IM_COL32(0, 200, 255, 255);
		const float _crossLength = a_radius * 1.8f;
		_pDrawList->AddCircle(_center, a_radius, _color, 20, 2.0f);
		_pDrawList->AddLine(ImVec2(_center.x - _crossLength, _center.y), ImVec2(_center.x + _crossLength, _center.y), _color, 1.5f);
		_pDrawList->AddLine(ImVec2(_center.x, _center.y - _crossLength), ImVec2(_center.x, _center.y + _crossLength), _color, 1.5f);

		if (!_isActive) return false;

		const ImVec2 _mouse = ImGui::GetMousePos();
		a_outDragPos = Math::Vector2(_mouse.x, _mouse.y);
		return true;
	}

	void ScreenPolyline(
		const Math::Vector2* a_pPoints,
		size_t a_count,
		const Math::Color& a_color,
		float a_thickness,
		bool a_isClosed)
	{
		if (a_pPoints == nullptr || a_count < 2) return;

		std::vector<ImVec2> _pointVec;
		_pointVec.reserve(a_count);
		for (size_t _i = 0; _i < a_count; ++_i)
		{
			_pointVec.push_back(ToImVec2(a_pPoints[_i]));
		}

		const ImU32 _color = ImGui::ColorConvertFloat4ToU32(ImVec4(a_color.r, a_color.g, a_color.b, a_color.a));
		ImGui::GetWindowDrawList()->AddPolyline(
			_pointVec.data(),
			static_cast<int>(_pointVec.size()),
			_color,
			a_isClosed ? ImDrawFlags_Closed : ImDrawFlags_None,
			a_thickness);
	}

	bool TranslateGizmo(const Math::Matrix& a_viewMat, const Math::Matrix& a_projMat, Math::Matrix& a_inoutMat, float a_snap)
	{
		const float _snapValues[3] = { a_snap, a_snap, a_snap };

		ImGuizmo::Manipulate(
			&a_viewMat._11,
			&a_projMat._11,
			ImGuizmo::OPERATION::TRANSLATE,
			ImGuizmo::MODE::WORLD,
			&a_inoutMat._11,
			nullptr,
			(a_snap > 0.0f) ? _snapValues : nullptr
		);

		return ImGuizmo::IsUsing();
	}

	//======================================================================================
	// ノードエディタ
	//======================================================================================
	void NodeLink(int a_linkID, int a_srcOutPinID, int a_dstInPinID)
	{
		ImNodes::Link(a_linkID, a_srcOutPinID, a_dstInPinID);
	}

	//======================================================================================
	// スコープ
	//======================================================================================
	IDScope::IDScope(int a_id)			{ ImGui::PushID(a_id); }
	IDScope::IDScope(const char* a_id)	{ ImGui::PushID(a_id); }
	IDScope::IDScope(const void* a_id)	{ ImGui::PushID(a_id); }
	IDScope::~IDScope()					{ ImGui::PopID(); }

	DisabledScope::DisabledScope(bool a_isDisabled)	{ ImGui::BeginDisabled(a_isDisabled); }
	DisabledScope::~DisabledScope()					{ ImGui::EndDisabled(); }

	IndentScope::IndentScope()	{ ImGui::Indent(); }
	IndentScope::~IndentScope()	{ ImGui::Unindent(); }

	ItemWidthScope::ItemWidthScope(float a_width)
	{
		// 行の値の幅にも使うので、こちらでも積んでおく
		s_itemWidthStack.push_back(a_width);
		ImGui::PushItemWidth(a_width);
	}
	ItemWidthScope::~ItemWidthScope()
	{
		s_itemWidthStack.pop_back();
		ImGui::PopItemWidth();
	}

	TreeScope::TreeScope(const char* a_label, bool a_isDefaultOpen, bool a_isSpanFullWidth)
	{
		ImGuiTreeNodeFlags _flags = ImGuiTreeNodeFlags_None;
		if (a_isDefaultOpen)	_flags |= ImGuiTreeNodeFlags_DefaultOpen;
		if (a_isSpanFullWidth)	_flags |= ImGuiTreeNodeFlags_SpanFullWidth;

		// ツリーのラベルは一覧の中身(名前など)であることが多いので整形しない
		m_isOpen = ImGui::TreeNodeEx(a_label, _flags);
	}
	TreeScope::~TreeScope()
	{
		// 閉じているときは TreePop しない(開いたときだけ積まれる)
		if (m_isOpen) ImGui::TreePop();
	}

	ComboScope::ComboScope(const char* a_label, const char* a_preview)
	{
		// ラベルは行の左の列に出す
		Row _row(a_label);
		m_isOpen = ImGui::BeginCombo(_row.ID(), a_preview);
		_row.Finish();
	}
	ComboScope::~ComboScope()
	{
		// 開いたときだけ閉じる
		if (m_isOpen) ImGui::EndCombo();
	}

	WindowScope::WindowScope(const char* a_name)
	{
		m_isVisible = ImGui::Begin(a_name);
	}
	WindowScope::~WindowScope()
	{
		// Begin は結果に関わらず End と対にする
		ImGui::End();
	}
}
