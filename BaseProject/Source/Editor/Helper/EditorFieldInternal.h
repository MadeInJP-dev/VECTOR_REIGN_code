#pragma once

#include "Engine/EditorField/EditorField.h"

//==========================================================================================
// EditorField の .cpp どうしで使う部品 : 表示名の整形・行(ラベルと値の列)・呼ぶ側が決めた幅
// (EditorField.cpp / EditorFieldAsset.cpp に分けてある)。
// 持ち回りの値(直前の行・幅の積み上げ)は inline 変数なので、どちらの .cpp からも同じものを見る
//==========================================================================================
namespace Engine::EditorField::Internal
{
	inline ImVec2 ToImVec2(const Math::Vector2& a_value)
	{
		return ImVec2(a_value.x, a_value.y);
	}

	// 小数の既定の書式
	inline const char* FloatFormat(const char* a_format)
	{
		return a_format ? a_format : "%.3f";
	}

	// 警告・エラーの文字色 : 呼ぶ側で色を決めさせないため、ここだけで持つ
	constexpr ImVec4 WARNING_COLOR = { 1.00f, 0.80f, 0.30f, 1.0f };
	constexpr ImVec4 ERROR_COLOR   = { 1.00f, 0.40f, 0.40f, 1.0f };

	//==================================================================================
	// ラベルの整形
	//
	// コードの上ではメンバ名に合わせて "maxSpeed" / "MaxSpeed" / "max_speed" と
	// 書き方がばらつくので、表示するときに "Max Speed" の形へ揃える。
	// ID には元の文字列を使うので、書き方を変えても ImGui の状態は崩れない。
	//
	//   ・小文字 -> 大文字 の境目で区切る       maxSpeed   -> Max Speed
	//   ・大文字が続いた後の 大文字+小文字 で区切る UVOffset   -> UV Offset
	//   ・単語の先頭の小文字は大文字にする         projInvMat -> Proj Inv Mat
	//   ・'_' は空白にする
	//   ・末尾に1文字だけ付いた大文字は区切らない   DoF        -> DoF
	//   ・英字以外(記号・数字・日本語)には触らない
	//==================================================================================
	inline bool IsLower(char a_c) { return a_c >= 'a' && a_c <= 'z'; }
	inline bool IsUpper(char a_c) { return a_c >= 'A' && a_c <= 'Z'; }

	inline std::string FormatLabelImpl(std::string_view a_src)
	{
		std::string _out;
		_out.reserve(a_src.size() + 8);

		const size_t _size = a_src.size();
		for (size_t _i = 0; _i < _size; ++_i)
		{
			char _c = a_src[_i];
			if (_c == '_') _c = ' ';

			if (_i > 0 && IsUpper(_c))
			{
				const char _prev = a_src[_i - 1];
				const char _next = (_i + 1 < _size) ? a_src[_i + 1] : '\0';

				// 大文字の並び(略語)の長さ : 1文字だけで終わるなら区切らない(DoF)
				size_t _upperRun = 0;
				while (_i + _upperRun < _size && IsUpper(a_src[_i + _upperRun])) ++_upperRun;

				const bool _isLowerToUpper = IsLower(_prev) && (IsLower(_next) || _upperRun >= 2);
				const bool _isAcronymEnd = IsUpper(_prev) && IsLower(_next);
				if (_isLowerToUpper || _isAcronymEnd) _out += ' ';
			}

			// 単語の先頭の小文字は大文字にする
			const bool _isWordHead = _out.empty() || _out.back() == ' ';
			if (_isWordHead && IsLower(_c)) _c = static_cast<char>(_c - 'a' + 'A');

			// 空白は続けない
			if (_c == ' ' && (_out.empty() || _out.back() == ' ')) continue;

			_out += _c;
		}

		while (!_out.empty() && _out.back() == ' ') _out.pop_back();
		return _out;
	}

	// 文字列そのもので引ける辞書にする(引くたびに std::string を作らないため)
	struct StringHash
	{
		using is_transparent = void;
		size_t operator()(std::string_view a_value) const { return std::hash<std::string_view>{}(a_value); }
	};

	// 表示用のラベル : "##" 以降(ID用)を落として整形したもの
	// 毎フレーム同じラベルが来るので、整形した結果を覚えておく
	inline const std::string& DisplayLabel(const char* a_label)
	{
		static std::unordered_map<std::string, std::string, StringHash, std::equal_to<>> s_cache;

		std::string_view _src = a_label ? a_label : "";
		if (const size_t _pos = _src.find("##"); _pos != std::string_view::npos)
		{
			_src = _src.substr(0, _pos);
		}

		if (auto _it = s_cache.find(_src); _it != s_cache.end()) return _it->second;
		return s_cache.emplace(std::string(_src), FormatLabelImpl(_src)).first->second;
	}

	// "##" で始まるラベルは列を作らない(値だけを出す)
	inline bool IsHiddenLabel(const char* a_label)
	{
		return a_label == nullptr || a_label[0] == '\0' || (a_label[0] == '#' && a_label[1] == '#');
	}

	// 表示は整形したラベル、ID は元の文字列にした ImGui 用のラベルを作る
	// ("Display###Original")。見出し・ボタンなど、ラベルを widget 自身が描くものに使う
	class DisplayID
	{
	public:
		explicit DisplayID(const char* a_label)
		{
			if (IsHiddenLabel(a_label))
			{
				m_pLabel = a_label;
				return;
			}
			snprintf(m_buff, sizeof(m_buff), "%s###%s", DisplayLabel(a_label).c_str(), a_label);
			m_pLabel = m_buff;
		}
		const char* Get() const { return m_pLabel; }

	private:
		char m_buff[256] = {};
		const char* m_pLabel = nullptr;
	};

	//==================================================================================
	// 行 : 左の列にラベル、右の列に値
	//
	// 値の欄にはラベルを描かせず("##元のラベル" を ID にする)、ラベルはこちらで描く。
	// 列の幅は窓の幅から決めるが、呼ぶ側が幅を決めているとき
	// (ItemWidthScope / SetNextItemWidth。ノードの中など)はそれを値の幅にする
	//==================================================================================

	// 呼ぶ側が決めた幅
	inline std::vector<float> s_itemWidthStack = {};
	inline float s_nextItemWidth = 0.0f;
	inline bool  s_hasNextItemWidth = false;

	// 直前の行 : Tooltip がラベルの上でも出るように覚えておく
	struct LastRow
	{
		int     frame = -1;
		ImGuiID itemID = 0;
		ImVec2  itemMin = {};
		ImVec2  labelMin = {};
		ImVec2  labelMax = {};
	};
	inline LastRow s_lastRow = {};

	// ラベルの列の幅(文字数ぶん)
	constexpr float LABEL_MIN_CHARS = 7.0f;
	constexpr float LABEL_MAX_CHARS = 14.0f;
	constexpr float LABEL_RATIO = 0.4f;		// 窓の幅に対するラベルの列の割合

	inline void CalcColumns(float& a_outLabelWidth, float& a_outValueWidth)
	{
		const float _font = ImGui::GetFontSize();
		const float _avail = ImGui::GetContentRegionAvail().x;

		if (s_hasNextItemWidth)
		{
			a_outLabelWidth = _font * LABEL_MIN_CHARS;
			a_outValueWidth = s_nextItemWidth;
			s_hasNextItemWidth = false;
			return;
		}
		if (!s_itemWidthStack.empty())
		{
			a_outLabelWidth = _font * LABEL_MIN_CHARS;
			a_outValueWidth = s_itemWidthStack.back();
			return;
		}

		a_outLabelWidth = std::clamp(_avail * LABEL_RATIO, _font * LABEL_MIN_CHARS, _font * LABEL_MAX_CHARS);
		a_outValueWidth = (std::max)(_avail - a_outLabelWidth, _font * 4.0f);
	}

	class Row
	{
	public:
		explicit Row(const char* a_label)
		{
			if (IsHiddenLabel(a_label))
			{
				// 列を作らないときは ImGui に任せる(呼ぶ側が決めた幅はそのまま効く)
				m_pID = a_label;
				s_hasNextItemWidth = false;
				return;
			}

			snprintf(m_idBuff, sizeof(m_idBuff), "##%s", a_label);
			m_pID = m_idBuff;
			m_hasLabel = true;

			float _labelWidth = 0.0f;
			CalcColumns(_labelWidth, m_valueWidth);
			DrawLabel(DisplayLabel(a_label), _labelWidth);
			ImGui::SetNextItemWidth(m_valueWidth);
		}
		~Row() { Finish(); }
		NON_COPYABLE_NON_MOVABLE(Row);

		// 値の欄を描き終えたら呼ぶ : 直前の行として覚える(デストラクタでも呼ばれる)
		void Finish()
		{
			if (!m_hasLabel || m_isFinished) return;
			m_isFinished = true;

			s_lastRow.frame = ImGui::GetFrameCount();
			s_lastRow.itemID = ImGui::GetItemID();
			s_lastRow.itemMin = ImGui::GetItemRectMin();
			s_lastRow.labelMin = m_labelMin;
			s_lastRow.labelMax = m_labelMax;
		}

		// 値の欄に渡すラベル(ID)
		const char* ID() const { return m_pID; }
		float ValueWidth() const { return m_valueWidth; }

	private:
		void DrawLabel(const std::string& a_text, float a_labelWidth)
		{
			const ImVec2 _start = ImGui::GetCursorScreenPos();
			const float _height = ImGui::GetFrameHeight();
			const float _right = _start.x + a_labelWidth - ImGui::GetStyle().ItemInnerSpacing.x;

			m_labelMin = _start;
			m_labelMax = ImVec2(_right, _start.y + _height);

			// 長いラベルは列で切る(値の欄へはみ出させない)
			ImGui::AlignTextToFramePadding();
			ImGui::PushClipRect(m_labelMin, m_labelMax, true);
			ImGui::TextUnformatted(a_text.c_str());
			ImGui::PopClipRect();

			// 切れているときはカーソルを乗せると全体を出す
			const bool _isClipped = ImGui::CalcTextSize(a_text.c_str()).x > (_right - _start.x);
			if (_isClipped && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(m_labelMin, m_labelMax))
			{
				ImGui::SetTooltip("%s", a_text.c_str());
			}

			// 値の列の頭へ
			ImGui::SameLine(0.0f, 0.0f);
			ImGui::SetCursorScreenPos(ImVec2(_start.x + a_labelWidth, _start.y));
		}

	private:
		char        m_idBuff[256] = {};
		const char* m_pID = nullptr;
		float       m_valueWidth = 0.0f;
		bool        m_hasLabel = false;
		bool        m_isFinished = false;
		ImVec2      m_labelMin = {};
		ImVec2      m_labelMax = {};
	};

	// ラベルの列を空けて、値の列から続きを描く(1つの欄が2行になるとき)
	inline float BeginValueColumn()
	{
		float _labelWidth = 0.0f;
		float _valueWidth = 0.0f;
		CalcColumns(_labelWidth, _valueWidth);

		const ImVec2 _pos = ImGui::GetCursorScreenPos();
		ImGui::SetCursorScreenPos(ImVec2(_pos.x + _labelWidth, _pos.y));
		ImGui::SetNextItemWidth(_valueWidth);
		return _valueWidth;
	}

	// 直前の項目(か、直前の行のラベル)にカーソルが乗っているか
	inline bool IsLastItemHovered()
	{
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) return true;

		const bool _isLastRow =
			s_lastRow.frame == ImGui::GetFrameCount() &&
			s_lastRow.itemID == ImGui::GetItemID() &&
			s_lastRow.itemMin.x == ImGui::GetItemRectMin().x &&
			s_lastRow.itemMin.y == ImGui::GetItemRectMin().y;

		return _isLastRow &&
			ImGui::IsWindowHovered() &&
			ImGui::IsMouseHoveringRect(s_lastRow.labelMin, s_lastRow.labelMax);
	}

	// 薄い文字・警告は窓の幅で折り返す(狭いインスペクタで切れないように)
	inline void TextWrappedColoredV(const ImVec4& a_color, const char* a_fmt, va_list a_args)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, a_color);
		ImGui::PushTextWrapPos(0.0f);
		ImGui::TextV(a_fmt, a_args);
		ImGui::PopTextWrapPos();
		ImGui::PopStyleColor();
	}
}
