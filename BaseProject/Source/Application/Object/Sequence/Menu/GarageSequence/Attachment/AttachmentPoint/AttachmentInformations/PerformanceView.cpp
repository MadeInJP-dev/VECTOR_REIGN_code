#include "PerformanceView.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/EditorField/EditorField.h"

#include "Application/Object/ObjectPicker.h"
#include "Application/Object/UI/Core/UIBase.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentPoint.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Common/GarageDecoration.h"

namespace App::Object::Garage
{
	namespace
	{
		// 性能の板の飾り(項目ごとのものは後ろに番号を付ける)
		constexpr const char* DECO_STAT_NAME = "StatName";		// 武器の名前
		constexpr const char* DECO_STAT_MODE = "StatMode";		// 撃ち方
		constexpr const char* DECO_STAT_DESC = "StatDesc";		// 説明
		constexpr const char* DECO_STAT_LABEL = "StatLabel";	// 項目名
		constexpr const char* DECO_STAT_VALUE = "StatValue";	// 値
		constexpr const char* DECO_STAT_BAR_BG = "StatBarBg";	// 棒の枠(この幅が満タン)
		constexpr const char* DECO_STAT_BAR = "StatBar";		// 棒
		constexpr const char* DECO_STAT_EQUIP = "StatEquip";	// 装備中の武器の棒

		constexpr float STAT_BAR_MIN_RATIO = 0.06f;	// 一番低い値でも棒が見えるように
		constexpr float STAT_BAR_RATE = 14.0f;		// 棒が目標の長さへ向かう速さ(指数減衰の係数)
		constexpr float STAT_BAR_EPSILON = 0.002f;	// これより近ければ目標に着いたとみなす

		/// <summary>
		/// 項目の飾りの名前(後ろに番号を付ける)
		/// </summary>
		/// <param name="a_base">飾りの名前の頭</param>
		/// <param name="a_row">項目の番号</param>
		/// <returns>飾りの名前</returns>
		std::string StatDecoName(const char* a_base, size_t a_row)
		{
			return std::string(a_base) + std::to_string(a_row);
		}
	}

	//======================================================================================
	// 出す : 出すものが変わったときだけ書き直す
	//======================================================================================
	void PerformanceView::Show(Engine::GameObject::ObjectContext& a_context, const AttachmentPoint* a_pPoint, const AttachmentItemBase* a_pHoverItem)
	{
		if (!a_pPoint)
		{
			m_pPoint = nullptr;
			m_isDirty = true;
			return;
		}

		// 項目が変わった・アイテムが作り直された : 持っているポインタを捨て、棒の満タンを出し直す
		if (a_pPoint != m_pPoint || a_pPoint->GetItemRevision() != m_itemRevision)
		{
			m_pPoint = a_pPoint;
			m_itemRevision = a_pPoint->GetItemRevision();
			m_pHoverItem = nullptr;
			m_pCurrentItem = nullptr;
			RebuildRange();
			m_isDirty = true;
		}

		const AttachmentItemBase* _pCurrent = m_pPoint->GetCurrentItem();
		const AttachmentItemBase* _pShow = a_pHoverItem ? a_pHoverItem : _pCurrent;
		if (m_isDirty || _pShow != m_pHoverItem || _pCurrent != m_pCurrentItem)
		{
			m_pHoverItem = _pShow;
			m_pCurrentItem = _pCurrent;
			m_isDirty = false;
			Write(a_context);
		}

		UpdateBars(a_context);
	}

	//======================================================================================
	// 板へ書き込む
	//--------------------------------------------------------------------------------------
	// 項目名はアイテムの種類が決める。出すアイテムが無ければ、項目の最初のアイテムから引く
	//======================================================================================
	void PerformanceView::Write(Engine::GameObject::ObjectContext& a_context)
	{
		if (!m_pPoint || !m_statPanelGUID.IsValid()) return;

		const AttachmentItemBase* _pShow = m_pHoverItem;
		const AttachmentItemBase* _pKind = _pShow ? _pShow : m_pPoint->GetItem(0);
		const bool _isValid = _pShow && _pShow->GetStats().isValid;
		const bool _hasEquipped = m_pCurrentItem && m_pCurrentItem->GetStats().isValid;

		SetDecorationText(a_context, m_statPanelGUID, DECO_STAT_NAME, _pShow ? _pShow->GetEntry().name : "EMPTY");
		SetDecorationText(a_context, m_statPanelGUID, DECO_STAT_MODE, _isValid ? _pShow->GetStats().mode : "");
		SetDecorationText(a_context, m_statPanelGUID, DECO_STAT_DESC, _pShow ? _pShow->GetEntry().description : "");

		for (size_t _row = 0; _row < AttachmentStats::ROW_COUNT; ++_row)
		{
			SetDecorationText(a_context, m_statPanelGUID, StatDecoName(DECO_STAT_LABEL, _row).c_str(), _pKind ? _pKind->GetStatLabel(_row) : "");
			SetDecorationText(a_context, m_statPanelGUID, StatDecoName(DECO_STAT_VALUE, _row).c_str(), _isValid ? _pShow->GetStats().textArray[_row] : "---");
			m_barGoalArray[_row] = _isValid ? CalcRatio(*_pShow, _row, _pShow->GetStats().valueArray[_row]) : 0.0f;

			// 装備中の武器の長さ(出しているのが装備中の武器なら重なる)
			m_equipGoalArray[_row] = _hasEquipped ? CalcRatio(*m_pCurrentItem, _row, m_pCurrentItem->GetStats().valueArray[_row]) : 0.0f;
		}
		m_isBarMoving = true;
	}

	//======================================================================================
	// 棒 : 今の長さから目標の長さへなだらかに寄せる(付け替えたときに差が目で追えるように)
	//======================================================================================
	void PerformanceView::UpdateBars(Engine::GameObject::ObjectContext& a_context)
	{
		if (!m_isBarMoving || !m_pPoint || !m_statPanelGUID.IsValid()) return;

		const float _t = 1.0f - std::exp(-STAT_BAR_RATE * a_context.dt);
		bool _isMoving = false;
		for (size_t _row = 0; _row < AttachmentStats::ROW_COUNT; ++_row)
		{
			float& _bar = m_barShownArray[_row];
			float& _equip = m_equipShownArray[_row];
			_bar += (m_barGoalArray[_row] - _bar) * _t;
			_equip += (m_equipGoalArray[_row] - _equip) * _t;

			// 着いたら目標ちょうどに合わせる
			if (std::abs(m_barGoalArray[_row] - _bar) < STAT_BAR_EPSILON) _bar = m_barGoalArray[_row];
			else _isMoving = true;
			if (std::abs(m_equipGoalArray[_row] - _equip) < STAT_BAR_EPSILON) _equip = m_equipGoalArray[_row];
			else _isMoving = true;

			const std::string _bgName = StatDecoName(DECO_STAT_BAR_BG, _row);
			SetDecorationBar(a_context, m_statPanelGUID, StatDecoName(DECO_STAT_BAR, _row), _bgName, _bar);
			SetDecorationBar(a_context, m_statPanelGUID, StatDecoName(DECO_STAT_EQUIP, _row), _bgName, _equip);
		}
		m_isBarMoving = _isMoving;
	}

	//======================================================================================
	// 棒の満タン : 開いている項目のアイテムの中で一番よい値
	//======================================================================================
	void PerformanceView::RebuildRange()
	{
		m_maxArray.fill(0.0f);
		m_minArray.fill(FLT_MAX);
		if (!m_pPoint) return;

		for (size_t _i = 0; _i < m_pPoint->GetItemCount(); ++_i)
		{
			const AttachmentItemBase* _pItem = m_pPoint->GetItem(_i);
			if (!_pItem || !_pItem->GetStats().isValid) continue;

			for (size_t _row = 0; _row < AttachmentStats::ROW_COUNT; ++_row)
			{
				const float _value = _pItem->GetStats().valueArray[_row];
				if (_value < 0.0f) continue;	// 上限なし
				m_maxArray[_row] = (std::max)(m_maxArray[_row], _value);
				m_minArray[_row] = (std::min)(m_minArray[_row], _value);
			}
		}
	}

	float PerformanceView::CalcRatio(const AttachmentItemBase& a_kind, size_t a_row, float a_value) const
	{
		if (a_row >= AttachmentStats::ROW_COUNT) return 0.0f;
		if (a_value < 0.0f) return 1.0f;	// 上限なし

		float _ratio = 0.0f;
		if (a_kind.IsLowerBetterStat(a_row))
		{
			// 小さいほどよい : 一番小さい値を満タンにする
			const float _min = m_minArray[a_row];
			_ratio = (a_value > 0.0f && _min < FLT_MAX) ? _min / a_value : 1.0f;
		}
		else
		{
			const float _max = m_maxArray[a_row];
			_ratio = (_max > 0.0f) ? a_value / _max : 0.0f;
		}
		return std::clamp(_ratio, STAT_BAR_MIN_RATIO, 1.0f);
	}

	//======================================================================================
	// シリアライズ
	//======================================================================================
	void PerformanceView::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& /*a_context*/)
	{
		a_ar.GUIDField("StatPanelGUID", m_statPanelGUID);

		if (a_ar.IsLoading())
		{
			m_pPoint = nullptr;
			m_pHoverItem = nullptr;
			m_pCurrentItem = nullptr;
			m_isDirty = true;
		}
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	void PerformanceView::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		Engine::EditorField::Header("UI");
		if (Picker::DrawCombo<UIBase>("StatPanel", a_context.pObjectManager, m_statPanelGUID)) m_isDirty = true;
		Engine::EditorField::HelpText("飾り : StatName / StatMode / StatDesc / StatLabel0〜4 / StatValue0〜4 / StatBarBg0〜4(満タンの幅)/ StatBar0〜4 / StatEquip0〜4");
	}
}
