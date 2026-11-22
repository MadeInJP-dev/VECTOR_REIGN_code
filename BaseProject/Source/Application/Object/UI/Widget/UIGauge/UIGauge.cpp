#include "UIGauge.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/ECS/World/World.h"
#include "Engine/EditorField/EditorField.h"

#include "Application/WorldResource/PlayerHUDResource.h"

//==========================================================================================
// UIGauge
//
// 現在値と最大値だけを受け取り、残量で横幅と色を変える。
//
// ・中身は飾り1つ
//     番号(Decoration::id)で指す。飾りなので、絵でも板ポリでも、枠付きでも同じように縮む。
//     縮めるのは DrawOverride の sizeScale(大きさだけに掛かる倍率)なので、
//     飾り側の値は書き換えない = 次のフレームへ汚れが残らない。
//
// ・ピボットだけは飾りへ書き込む
//     「左端を固定して右から減る」はピボットが左端(0)であることが前提。
//     ここを合わせておかないと中央から両側へ縮んでしまうので、
//     設定した向きに合わせて毎フレーム同じ値を入れ直している。
//     毎フレーム動く値ではないため、汚れとしては残らない。
//==========================================================================================
namespace App::Object
{
	//======================================================================================
	// 値
	//======================================================================================
	void UIGauge::SetValue(float a_current, float a_max, float a_min)
	{
		m_max = a_max;
		m_min = a_min;
		m_current = a_current;
		m_hasValue = true;
	}

	void UIGauge::ClearValue()
	{
		m_hasValue = false;
		m_isLocked = false;
	}

	void UIGauge::SetLocked(bool a_isLocked)
	{
		m_isLocked = a_isLocked;
	}

	float UIGauge::GetRatio() const
	{
		// 最大値が入っていないものは空として扱う。
		// 0除算を避けるためだけでなく、「まだ値が入っていない」ことを
		// 満タンで見せてしまわないため
		if (m_max <= m_min) return 0.0f;

		return std::clamp((m_current - m_min) / (m_max - m_min), 0.0f, 1.0f);
	}

	//======================================================================================
	// 更新
	//======================================================================================
	void UIGauge::Update(Engine::GameObject::ObjectContext& a_context)
	{
		// カーソルの判定と飾りのアニメーション
		UIBase::Update(a_context);

		//------------------------------------------------------------------
		// 値の取り込み
		//
		// 見る相手も値も毎フレーム引き直す。覚え込むと、
		// ロックが外れた・敵が消えた・武器を持ち替えた のいずれも取りこぼす。
		// Manual のときは、入れるのは外(SetValue / ClearValue / SetLocked)なので、ここは何もしない
		//------------------------------------------------------------------
		if (m_source != EGaugeSource::Manual)
		{
			m_hasValue = PickValue(a_context);
		}
	}

	//======================================================================================
	// 事後更新
	//--------------------------------------------------------------------------------------
	// 値に応じた処理は全員の Update の後で行う。
	// 値を入れる側がこのゲージより後に Update されても、同じフレームの値で見せられる
	//======================================================================================
	void UIGauge::PostUpdate(Engine::GameObject::ObjectContext& a_context)
	{
		// 伸び縮みの向きへピボットを合わせる
		ApplyFillPivot();

		// 数値の流し込み
		ApplyValueText();

		// 満タンになった瞬間の光
		UpdateFullFlash(a_context.dt);

		// 使えない間の点滅は、使えなくなった瞬間から数える(いつも明るい側から始まるように)
		m_lockedTime = (m_hasValue && m_isLocked) ? (m_lockedTime + a_context.dt) : 0.0f;

		// テープの流れる位置
		UpdateTapeValue(a_context.dt);
	}

	//======================================================================================
	// テープ表示 : 流れる位置
	//--------------------------------------------------------------------------------------
	// 実際の値へ指数で寄せる。高度は真下の地面を引き直すので、
	// 段差の上を通るとパッと変わる。目盛りまで跳ぶと読みにくいので、流れだけなめらかにする
	// (数値の飾りは実際の値のまま)
	//======================================================================================
	void UIGauge::UpdateTapeValue(float a_dt)
	{
		if (!IsTape() || !m_hasValue) return;

		if (!m_hasTapeValue || m_tape.followRate <= 0.0f)
		{
			m_tapeValue = m_current;
			m_hasTapeValue = true;
			return;
		}

		const float _t = 1.0f - std::exp(-m_tape.followRate * a_dt);
		m_tapeValue += (m_current - m_tapeValue) * _t;
	}

	//======================================================================================
	// テープ表示 : 目盛りを描く
	//--------------------------------------------------------------------------------------
	// 目盛り n(値 = n × valueStep)の高さは、中心から (今の値 − 目盛りの値) × 1値あたりの px。
	// 画面の y は下向きなので、値が上がると目盛りは下へ流れる
	//======================================================================================
	void UIGauge::DrawTape(Engine::GameObject::ObjectContext& a_context, int a_minorIndex, int a_majorIndex)
	{
		if (m_tape.valueStep <= 0.0f || m_tape.spacing <= 0.0f || m_tape.length <= 0.0f) return;

		const Engine::GameObject::SpriteTransform _world = CalcWorldTransform();
		const float _half = m_tape.length * 0.5f;
		const float _pxPerValue = m_tape.spacing / m_tape.valueStep;
		const float _halfValue = _half / _pxPerValue;

		// 見える範囲の目盛りの番号。最小値より下(高度の地面の下など)は描かない
		const int _minIndex = static_cast<int>(std::ceil(m_min / m_tape.valueStep));
		const int _first = std::max(static_cast<int>(std::ceil((m_tapeValue - _halfValue) / m_tape.valueStep)), _minIndex);
		const int _last = static_cast<int>(std::floor((m_tapeValue + _halfValue) / m_tape.valueStep));

		for (int _n = _first; _n <= _last; ++_n)
		{
			const float _y = (m_tapeValue - static_cast<float>(_n) * m_tape.valueStep) * _pxPerValue;

			// 両端で薄くする
			const float _edge = _half - std::abs(_y);
			const float _alpha = (m_tape.fadeLength > 0.0f) ? std::clamp(_edge / m_tape.fadeLength, 0.0f, 1.0f) : 1.0f;
			if (_alpha <= 0.0f) continue;

			const bool _isMajor = (m_tape.majorEvery > 0) && (((_n % m_tape.majorEvery) + m_tape.majorEvery) % m_tape.majorEvery == 0);
			const int _index = (_isMajor && a_majorIndex >= 0) ? a_majorIndex : a_minorIndex;

			Decoration::DrawOverride _override = {};
			_override.isUsePos = true;
			_override.pixelPos = _world.pixelPos + Math::Vector2(0.0f, _y * _world.scale);
			_override.tint.a = _alpha;
			DrawDecorationAt(a_context, static_cast<size_t>(_index), _override);
		}
	}

	//======================================================================================
	// 使えない間の点滅の濃さ
	//--------------------------------------------------------------------------------------
	// 0 秒で 1(濃い)から始まり、1周で 1 へ戻る余弦の波
	//======================================================================================
	float UIGauge::CalcLockedBlink() const
	{
		if (m_lockedBlinkInterval <= 0.0f) return 1.0f;

		const float _phase = m_lockedTime / m_lockedBlinkInterval * DirectX::XM_2PI;
		return 0.5f + 0.5f * std::cos(_phase);
	}

	//======================================================================================
	// 満タンになった瞬間の光
	//--------------------------------------------------------------------------------------
	// 値が取れていないフレームは満タンでないものとして扱う。
	// 取れない間に満タンのままだと、次に取れたときに光らないため
	//======================================================================================
	void UIGauge::UpdateFullFlash(float a_dt)
	{
		const bool _isFull = m_hasValue && (GetRatio() >= 1.0f);

		if (m_isFlashOnFull && _isFull && !m_wasFull)
		{
			m_fullFlashTimer = m_fullFlashTime;
			m_flashColor = m_fullFlashColor;
			m_isUseFlash = false;
			PlayPulse();
		}

		// 満タンから減った瞬間(撃った瞬間など)。値が取れなくなったときは光らせない
		if (m_isFlashOnUse && m_hasValue && !_isFull && m_wasFull)
		{
			m_fullFlashTimer = m_fullFlashTime;
			m_flashColor = m_useFlashColor;
			m_isUseFlash = true;
			PlayPulse();
		}
		m_wasFull = _isFull;

		if (m_fullFlashTimer > 0.0f)
		{
			m_fullFlashTimer = (std::max)(0.0f, m_fullFlashTimer - a_dt);
		}
	}

	//======================================================================================
	// 値を取る
	//--------------------------------------------------------------------------------------
	// 見る相手も値も HUDGatherSystem が PlayerHUDResource へ集めてある。ここは引くだけ。
	// 毎フレーム引き直すので、ロックが外れた・敵が消えた・武器を持ち替えた のいずれにも追従する
	//======================================================================================
	namespace
	{
		// 見る相手 : Manual は相手を持たない(値は SetValue で入れる)
		bool ToHUDSubject(EGaugeTarget a_target, WorldResource::EHUDSubject& a_outSubject)
		{
			switch (a_target)
			{
			case EGaugeTarget::Player:				a_outSubject = WorldResource::EHUDSubject::Player;		return true;
			case EGaugeTarget::LockedEnemy:			a_outSubject = WorldResource::EHUDSubject::LockedEnemy;	return true;
			case EGaugeTarget::PlayerRightWeapon:	a_outSubject = WorldResource::EHUDSubject::RightWeapon;	return true;
			case EGaugeTarget::PlayerLeftWeapon:	a_outSubject = WorldResource::EHUDSubject::LeftWeapon;	return true;
			case EGaugeTarget::PlayerRightShoulderWeapon:	a_outSubject = WorldResource::EHUDSubject::RightShoulderWeapon;	return true;
			case EGaugeTarget::PlayerLeftShoulderWeapon:	a_outSubject = WorldResource::EHUDSubject::LeftShoulderWeapon;	return true;

			case EGaugeTarget::Manual:
			default:								return false;
			}
		}

		// 見る値 : Manual はコンポーネントを見ない
		bool ToHUDGaugeKind(EGaugeSource a_source, WorldResource::EHUDGaugeKind& a_outKind)
		{
			switch (a_source)
			{
			case EGaugeSource::Health:		a_outKind = WorldResource::EHUDGaugeKind::Health;		return true;
			case EGaugeSource::BoostFuel:	a_outKind = WorldResource::EHUDGaugeKind::BoostFuel;		return true;
			case EGaugeSource::Overheat:	a_outKind = WorldResource::EHUDGaugeKind::Overheat;		return true;
			case EGaugeSource::ChargeDash:	a_outKind = WorldResource::EHUDGaugeKind::ChargeDash;	return true;
			case EGaugeSource::Magazine:	a_outKind = WorldResource::EHUDGaugeKind::Magazine;		return true;
			case EGaugeSource::Altitude:	a_outKind = WorldResource::EHUDGaugeKind::Altitude;		return true;
			case EGaugeSource::Speed:		a_outKind = WorldResource::EHUDGaugeKind::Speed;			return true;
			case EGaugeSource::FireInterval:	a_outKind = WorldResource::EHUDGaugeKind::FireInterval;	return true;

			case EGaugeSource::Manual:
			default:						return false;
			}
		}
	}

	bool UIGauge::PickValue(Engine::GameObject::ObjectContext& a_context)
	{
		WorldResource::EHUDSubject _subject = {};
		WorldResource::EHUDGaugeKind _kind = {};
		if (!ToHUDSubject(m_target, _subject)) return false;
		if (!ToHUDGaugeKind(m_source, _kind)) return false;

		auto* _pWorld = a_context.pWorld;
		if (!_pWorld) return false;
		if (!_pWorld->HasResource<WorldResource::PlayerHUDResource>()) return false;

		// 相手が居ない・そのコンポーネントを持っていないときは isValid が立っていない
		const auto& _hud = _pWorld->GetResource<WorldResource::PlayerHUDResource>();
		const WorldResource::HUDGaugeValue& _value = _hud.GetGauge(_subject, _kind);
		if (!_value.isValid)
		{
			m_isLocked = false;
			return false;
		}

		m_max = (m_maxOverride > 0.0f) ? m_maxOverride : _value.max;
		m_min = 0.0f;
		m_isLocked = _value.isLocked;

		// 反転 : 溜まるほど悪い値(熱など)を「あとどれだけ使えるか」で出す
		m_current = m_isInvertRatio ? (m_max - _value.current) : _value.current;
		return true;
	}

	//======================================================================================
	// 中身のピボットを合わせる
	//======================================================================================
	void UIGauge::ApplyFillPivot()
	{
		// 一度だけ合わせるので、コントローラー用の組の中身(同じ番号)にも合わせておく
		if (m_fillDecorationId == 0) return;

		ForEachDecorationSet([this](Decoration::UIDecoration& a_decoration)
			{
				Decoration::UIDecorationElementBase* _pFill = a_decoration.FindElementById(Decoration::ElementID(m_fillDecorationId));
				if (_pFill == nullptr) return;

				// 動かさない場所を固定する。
				// 横幅(縦のゲージなら高さ)に残量を掛けるだけなので、ピボットを置いた場所がそのまま
				// 「減っても動かない点」になる。縮めない側のピボットは触らない
				Math::Vector2 _pivot = _pFill->GetPivot();
				switch (m_fillAnchor)
				{
				case EGaugeAnchor::Right:  _pivot.x = 1.0f; break;	// 右端を固定 : 左から減る
				case EGaugeAnchor::Center: _pivot.x = 0.5f; break;	// 中央を固定 : 両側から減る
				case EGaugeAnchor::Bottom: _pivot.y = 1.0f; break;	// 下端を固定 : 上から減る(下が +Y)
				case EGaugeAnchor::Top:    _pivot.y = 0.0f; break;	// 上端を固定 : 下から減る

				case EGaugeAnchor::Left:
				default:                   _pivot.x = 0.0f; break;	// 左端を固定 : 右から減る
				}
				_pFill->SetPivot(_pivot);
			});
	}

	//======================================================================================
	// 数値を流し込む
	//--------------------------------------------------------------------------------------
	// 文字は毎フレーム組み直すと、値が変わっていないのに文字列を作り直すことになる。
	// 変わったときだけ書き換える
	//======================================================================================
	void UIGauge::ApplyValueText()
	{
		if (m_textFormat == EGaugeTextFormat::None) return;

		Decoration::UITextElement* _pText = FindDecorationAs<Decoration::UITextElement>(m_textDecorationId);
		if (_pText == nullptr) return;

		const std::string _text = MakeValueText();
		if (_text == m_appliedText && _pText->GetValue() == _text) return;

		_pText->SetValue(_text);
		m_appliedText = _text;
	}

	//======================================================================================
	// 出す文字列を作る
	//======================================================================================
	std::string UIGauge::MakeValueText() const
	{
		const int _decimals = std::clamp(m_decimals, 0, 4);

		char _format[16] = {};
		std::snprintf(_format, sizeof(_format), "%%.%df", _decimals);

		char _current[32] = {};
		std::snprintf(_current, sizeof(_current), _format, m_current);

		switch (m_textFormat)
		{
		case EGaugeTextFormat::ValueAndMax:
		{
			char _max[32] = {};
			std::snprintf(_max, sizeof(_max), _format, m_max);

			return std::string(_current) + "/" + _max;
		}

		case EGaugeTextFormat::Percent:
		{
			char _percent[32] = {};
			std::snprintf(_percent, sizeof(_percent), _format, GetRatio() * 100.0f);

			return std::string(_percent) + "%";
		}

		case EGaugeTextFormat::Value:
		default:
			return _current;
		}
	}

	//======================================================================================
	// 残量に対応する色
	//--------------------------------------------------------------------------------------
	// 並びは残量の小さい順。両端より外は端の色をそのまま使う。
	//======================================================================================
	Math::Color UIGauge::CalcGaugeColor(float a_ratio) const
	{
		if (m_colorStopVec.empty()) return Engine::Color::WHITE;

		// 端より外
		if (a_ratio <= m_colorStopVec.front().ratio) return m_colorStopVec.front().color;
		if (a_ratio >= m_colorStopVec.back().ratio)  return m_colorStopVec.back().color;

		for (size_t _i = 0; _i + 1 < m_colorStopVec.size(); ++_i)
		{
			const GaugeColorStop& _low = m_colorStopVec[_i];
			const GaugeColorStop& _high = m_colorStopVec[_i + 1];

			if (a_ratio < _low.ratio || a_ratio >= _high.ratio) continue;

			// しきい値で切り替えるなら、下側の色をそのまま使う
			if (!m_isBlendColor) return _low.color;

			const float _width = _high.ratio - _low.ratio;
			if (_width <= 1e-6f) return _low.color;

			return Math::Color::Lerp(_low.color, _high.color, (a_ratio - _low.ratio) / _width);
		}

		return m_colorStopVec.back().color;
	}

	//======================================================================================
	// 描画
	//--------------------------------------------------------------------------------------
	// 飾りを配列順に回して、中身の1つだけ差し替えを掛ける。
	// まとめて描く DrawDecorations を使わないのは、重なり順(配列順)を保ったまま
	// 1つだけ別扱いにしたいため
	//======================================================================================
	void UIGauge::Draw(Engine::GameObject::ObjectContext& a_context)
	{
		// 消える演出の最中は Visible が切れていても描くので、描くかどうかはこちらで見る
		if (!IsDrawnInHierarchy(a_context)) return;

		// 値が取れていないフレームは何も出さない。
		// Visible を落とさないのは、進行役が握っている出し入れと取り合わないため
		if (m_isHideWhenNoValue && !m_hasValue) return;

		const float _ratio = GetRatio();
		const int _fillIndex = FindDecorationIndexById(m_fillDecorationId);

		// 中身へ掛ける差し替え : 横だけ(縦のゲージなら縦だけ)縮めて、残量の色を乗せる
		Decoration::DrawOverride _fillOverride = {};
		_fillOverride.sizeScale = IsVerticalFill() ? Math::Vector2(1.0f, _ratio) : Math::Vector2(_ratio, 1.0f);
		_fillOverride.tint = CalcGaugeColor(_ratio);

		// 満タンになった瞬間・減った瞬間の光 : 光の色から残量の色へ戻す。
		// 減った瞬間は中身が空に近いので、枠いっぱいにも同じ色を薄く敷いて見えるようにする
		Decoration::DrawOverride _useFlashBackOverride = {};
		bool _isUseFlashBack = false;
		if (m_fullFlashTimer > 0.0f && m_fullFlashTime > 0.0f)
		{
			const float _t = std::clamp(m_fullFlashTimer / m_fullFlashTime, 0.0f, 1.0f);
			_fillOverride.tint = Math::Color::Lerp(_fillOverride.tint, m_flashColor, _t * _t);

			if (m_isUseFlash)
			{
				_isUseFlashBack = true;
				_useFlashBackOverride.tint = m_flashColor;
				_useFlashBackOverride.tint.a *= 0.6f * _t * _t;
			}
		}

		// 使えない間の点滅 : 中身を点滅の色にし、枠いっぱいにも薄く敷く。
		// 中身だけだと、使えなくなった直後(中身が空)に何も光らない
		const bool _isLockedBlink = m_isBlinkWhenLocked && m_isLocked;
		Decoration::DrawOverride _lockedBackOverride = {};
		if (_isLockedBlink)
		{
			const float _blink = CalcLockedBlink();

			_fillOverride.tint = m_lockedColor;
			_fillOverride.tint.a *= 0.45f + 0.55f * _blink;

			_lockedBackOverride.tint = m_lockedColor;
			_lockedBackOverride.tint.a *= 0.1f + 0.25f * _blink;
		}

		// テープ表示の目盛り。区切りの目盛りは細かい目盛りの順番でまとめて描く
		const int _tapeMinorIndex = IsTape() ? FindDecorationIndexById(m_tape.minorDecorationId) : -1;
		const int _tapeMajorIndex = IsTape() ? FindDecorationIndexById(m_tape.majorDecorationId) : -1;

		// 添え字は出している組のもの(FindDecorationIndexById と DrawDecorationAt も同じ組を見る)
		for (size_t _i = 0; _i < GetDecoration().GetElementCount(); ++_i)
		{
			if (_tapeMinorIndex >= 0 && static_cast<int>(_i) == _tapeMinorIndex)
			{
				DrawTape(a_context, _tapeMinorIndex, _tapeMajorIndex);
				continue;
			}
			if (_tapeMinorIndex >= 0 && static_cast<int>(_i) == _tapeMajorIndex) continue;

			if (static_cast<int>(_i) == _fillIndex)
			{
				// 点滅の下敷き : 中身の飾りを枠いっぱいの長さで薄く描く
				if (_isLockedBlink)
				{
					DrawDecorationAt(a_context, _i, _lockedBackOverride);
				}

				// 減った瞬間の光の下敷き
				if (_isUseFlashBack)
				{
					DrawDecorationAt(a_context, _i, _useFlashBackOverride);
				}

				// 空のときは幅0なので、描画側が弾いて何も出ない
				DrawDecorationAt(a_context, _i, _fillOverride);
				continue;
			}

			DrawDecorationAt(a_context, _i);
		}
	}

	//======================================================================================
	// シリアライズ
	//======================================================================================
	void UIGauge::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context)
	{
		// 位置・色・飾りなどの共通ぶん
		UIBase::Archive(a_ar, a_context);

		// ここから下は UIGauge のぶん。基底(UIBase)とは区切りを分けてあるので、
		// どちらに足しても互いの読み出しはずれない。足すときはこの区切りの末尾へ
		Engine::Persistence::ArchiveSection _section(a_ar, "UIGauge");

		a_ar.Field("Anchor", m_fillAnchor);

		//----------------------------------------------------------------------
		// 残量ごとの色
		//----------------------------------------------------------------------
		size_t _stopCount = m_colorStopVec.size();
		if (a_ar.BeginArray("ColorStops", _stopCount))
		{
			m_colorStopVec.resize(_stopCount);

			for (size_t _i = 0; _i < _stopCount; ++_i)
			{
				if (!a_ar.BeginObject(_i)) continue;

				a_ar.Field("ratio", m_colorStopVec[_i].ratio);
				a_ar.Field("color", m_colorStopVec[_i].color);

				a_ar.EndObject();
			}
			a_ar.EndArray();
		}

		a_ar.Field("IsBlendColor", m_isBlendColor);

		//----------------------------------------------------------------------
		// 数値
		//----------------------------------------------------------------------
		a_ar.Field("TextFormat", m_textFormat);
		a_ar.Field("Decimals", m_decimals);

		//----------------------------------------------------------------------
		// どこから値を取るか
		//----------------------------------------------------------------------
		a_ar.Field("Target", m_target);
		a_ar.Field("Source", m_source);
		a_ar.Field("IsHideWhenNoValue", m_isHideWhenNoValue);

		// ---- ここから下は区切りを入れた後に足したもの : 追加は必ず末尾へ ----
		// 区切りを持たない古い .ob* には無いので読まない
		if (!a_ar.IsLegacyLayout())
		{
			a_ar.Field("FillDecorationId", m_fillDecorationId);
			a_ar.Field("TextDecorationId", m_textDecorationId);
			a_ar.Field("MaxOverride", m_maxOverride);
			a_ar.Field("IsFlashOnFull", m_isFlashOnFull);
			a_ar.Field("FullFlashTime", m_fullFlashTime);
			a_ar.Field("FullFlashColor", m_fullFlashColor);
			a_ar.Field("IsInvertRatio", m_isInvertRatio);
			a_ar.Field("IsBlinkWhenLocked", m_isBlinkWhenLocked);
			a_ar.Field("LockedColor", m_lockedColor);
			a_ar.Field("LockedBlinkInterval", m_lockedBlinkInterval);
			a_ar.Field("IsFlashOnUse", m_isFlashOnUse);
			a_ar.Field("UseFlashColor", m_useFlashColor);
			a_ar.Field("TapeMinorDecorationId", m_tape.minorDecorationId);
			a_ar.Field("TapeMajorDecorationId", m_tape.majorDecorationId);
			a_ar.Field("TapeValueStep", m_tape.valueStep);
			a_ar.Field("TapeMajorEvery", m_tape.majorEvery);
			a_ar.Field("TapeSpacing", m_tape.spacing);
			a_ar.Field("TapeLength", m_tape.length);
			a_ar.Field("TapeFadeLength", m_tape.fadeLength);
			a_ar.Field("TapeFollowRate", m_tape.followRate);
		}

		if (a_ar.IsLoading())
		{
			// 流し込み直させる
			m_appliedText.clear();
			m_hasTapeValue = false;
		}
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	void UIGauge::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		UIBase::DrawInspector(a_context);

		//----------------------------------------------------------------------
		// どこから値を取るか
		//----------------------------------------------------------------------
		Engine::EditorField::Header("Source");

		Engine::EditorField::Field("Target", m_target);
		Engine::EditorField::Tooltip("見るエンティティの決め方");

		Engine::EditorField::Field("Source", m_source);
		Engine::EditorField::Tooltip("見るコンポーネント。持っていなければ何も出ない");

		if (m_source != EGaugeSource::Manual)
		{
			Engine::EditorField::Field("HideWhenNoValue", m_isHideWhenNoValue);
			Engine::EditorField::Tooltip("値が取れないフレームは描かない(ロックしていない等)");

			Engine::EditorField::Field("MaxOverride", m_maxOverride, 1.0f, 0.0f, 100000.0f);
			Engine::EditorField::Tooltip("満タンとして見せる値。0 なら見ている値の最大をそのまま使う(高度など)");

			Engine::EditorField::Field("InvertRatio", m_isInvertRatio);
			Engine::EditorField::Tooltip("取った値を「最大 − 値」にして出す。熱のように溜まるほど悪い値を「あと使える量」で見せる");

			Engine::EditorField::Field("BlinkWhenLocked", m_isBlinkWhenLocked);
			Engine::EditorField::Tooltip("使えない間(オーバーヒートで撃てない間など)に点滅させる");
			if (m_isBlinkWhenLocked)
			{
				Engine::EditorField::Field("LockedColor", m_lockedColor);
				Engine::EditorField::Field("LockedBlinkInterval (s)", m_lockedBlinkInterval, 0.01f, 0.0f, 3.0f);
			}

			// 今取れているかが分かるようにしておく
			if (m_target == EGaugeTarget::Manual)
			{
				Engine::EditorField::HelpText("Target が Manual のときは値を取れない(Source も Manual にして SetValue で入れる)");
			}
			else
			{
				Engine::EditorField::Value("Value", "%s", m_hasValue ? "ok" : "none (相手が居ない/コンポーネントなし)");
			}
		}

		Engine::EditorField::Header("Gauge");

		//----------------------------------------------------------------------
		// 中身
		//----------------------------------------------------------------------
		DrawDecorationPicker("FillDecoration", m_fillDecorationId);
		Engine::EditorField::Tooltip("横幅(Anchor が Bottom / Top なら高さ)を縮める飾り。番号で指すので、名前を変えても外れない");

		// 指している飾りが本当にあるか、その場で分かるようにしておく
		if (FindDecorationIndexById(m_fillDecorationId) < 0)
		{
			Engine::EditorField::ErrorText("中身の飾りが選ばれていません");
		}

		Engine::EditorField::Field("Anchor", m_fillAnchor);
		Engine::EditorField::Tooltip("減っても動かない場所。Center は両側から均等に減る。Bottom / Top は縦に縮む");

		//----------------------------------------------------------------------
		// 色
		//----------------------------------------------------------------------
		Engine::EditorField::Header("Color");

		Engine::EditorField::Field("BlendColor", m_isBlendColor);
		Engine::EditorField::Tooltip("切ると、しきい値でパッと切り替わる");

		int _removeIndex = -1;

		for (size_t _i = 0; _i < m_colorStopVec.size(); ++_i)
		{
			Engine::EditorField::IDScope _id(static_cast<int>(_i));

			// ボタンを先に置く : 後ろへ並べると幅を取られて押しにくい
			if (Engine::EditorField::DeleteSmallButton("X")) _removeIndex = static_cast<int>(_i);

			Engine::EditorField::SameLine();
			Engine::EditorField::SetNextItemWidth(80.0f);
			if (Engine::EditorField::Field("##ratio", m_colorStopVec[_i].ratio, 0.01f, 0.0f, 1.0f))
			{
				m_colorStopVec[_i].ratio = std::clamp(m_colorStopVec[_i].ratio, 0.0f, 1.0f);
			}

			Engine::EditorField::SameLine();
			Engine::EditorField::Field("##color", m_colorStopVec[_i].color);
		}

		if (_removeIndex >= 0) m_colorStopVec.erase(m_colorStopVec.begin() + _removeIndex);

		if (Engine::EditorField::CreateButton("Add Color Stop"))
		{
			m_colorStopVec.push_back({});
		}

		Engine::EditorField::SameLine();
		if (Engine::EditorField::Button("Sort"))
		{
			// 残量の小さい順に並んでいることが前提の作りなので、ここで直せるようにしておく
			std::sort(m_colorStopVec.begin(), m_colorStopVec.end(),
				[](const GaugeColorStop& a, const GaugeColorStop& b) { return a.ratio < b.ratio; });
		}
		Engine::EditorField::Tooltip("残量の小さい順に並べること(Sort で整う)");

		//----------------------------------------------------------------------
		// 満タンになった瞬間の光
		//----------------------------------------------------------------------
		Engine::EditorField::Header("Full Flash");

		Engine::EditorField::Field("FlashOnFull", m_isFlashOnFull);
		Engine::EditorField::Tooltip("満タンになった瞬間に中身を光らせ、Pulse の演出を流す(チャージの溜まりきりなど)");

		Engine::EditorField::Field("FlashOnUse", m_isFlashOnUse);
		Engine::EditorField::Tooltip("満タンから減った瞬間(撃った瞬間など)に光らせ、Pulse の演出を流す");

		if (m_isFlashOnFull || m_isFlashOnUse)
		{
			Engine::EditorField::Field("FlashTime (s)", m_fullFlashTime, 0.01f, 0.0f, 3.0f);
		}
		if (m_isFlashOnFull)
		{
			Engine::EditorField::Field("FlashColor", m_fullFlashColor);
		}
		if (m_isFlashOnUse)
		{
			Engine::EditorField::Field("UseFlashColor", m_useFlashColor);
		}

		//----------------------------------------------------------------------
		// 数値
		//----------------------------------------------------------------------
		Engine::EditorField::Header("Value Text");

		Engine::EditorField::Field("TextFormat", m_textFormat);

		if (m_textFormat != EGaugeTextFormat::None)
		{
			if (DrawDecorationPicker("TextDecoration", m_textDecorationId, Decoration::EElementType::Text))
			{
				m_appliedText.clear();	// 選び直したらすぐ流し込む
			}
			Engine::EditorField::Tooltip("数値を流し込む Text 飾り。置き場所はその飾りの OffsetPos");

			const Decoration::UIDecorationElementBase* _pText = FindDecorationById(m_textDecorationId);
			if (_pText == nullptr)
			{
				Engine::EditorField::ErrorText("数値の飾りが選ばれていません");
			}
			else if (_pText->GetType() != Decoration::EElementType::Text)
			{
				Engine::EditorField::WarningText("その飾りが Text ではありません");
			}

			if (Engine::EditorField::Field("Decimals", m_decimals, 1, 0, 4))
			{
				m_decimals = std::clamp(m_decimals, 0, 4);
				m_appliedText.clear();	// 桁を変えたらすぐ出し直す
			}
		}

		//----------------------------------------------------------------------
		// 値 : 実行中は入れる側が毎フレーム書き換える。
		//      ここで動かせるのは見た目を詰めるため
		//----------------------------------------------------------------------
		Engine::EditorField::Header("Value");

		if (m_source == EGaugeSource::Manual)
		{
			Engine::EditorField::HelpText("実行中は SetValue を呼ぶ側の値で上書きされる");
		}
		else
		{
			Engine::EditorField::HelpText("実行中は見ているコンポーネントの値で毎フレーム上書きされる");
		}

		Engine::EditorField::Field("Max", m_max, 1.0f, 0.0f, 100000.0f);
		Engine::EditorField::Slider("Current", m_current, 0.0f, std::max(m_max, 1.0f));

		Engine::EditorField::Value("Ratio", "%.0f %%", GetRatio() * 100.0f);

		DrawTapeInspector();
	}

	//======================================================================================
	// テープ表示のインスペクター
	//======================================================================================
	void UIGauge::DrawTapeInspector()
	{
		Engine::EditorField::Header("Tape");

		if (DrawDecorationPicker("MinorDecoration", m_tape.minorDecorationId))
		{
			m_hasTapeValue = false;
		}
		Engine::EditorField::Tooltip("細かい目盛りの飾り。選ぶとテープ表示(値に合わせて目盛りが縦に流れる)になる。OffsetPos.y は 0 にしておく");

		if (!IsTape()) return;

		DrawDecorationPicker("MajorDecoration", m_tape.majorDecorationId);
		Engine::EditorField::Tooltip("区切りの目盛りの飾り。無ければ細かい目盛りで描く");

		Engine::EditorField::Field("ValueStep", m_tape.valueStep, 0.1f, 0.01f, 10000.0f);
		Engine::EditorField::Tooltip("目盛り1つぶんの値");

		Engine::EditorField::Field("MajorEvery", m_tape.majorEvery, 1, 0, 100);
		Engine::EditorField::Tooltip("何目盛りごとに区切りの目盛りにするか。0 で区切らない");

		Engine::EditorField::Field("Spacing (px)", m_tape.spacing, 0.1f, 1.0f, 200.0f);
		Engine::EditorField::Field("Length (px)", m_tape.length, 1.0f, 1.0f, 2000.0f);
		Engine::EditorField::Tooltip("見える長さ。中心が今の値");

		Engine::EditorField::Field("FadeLength (px)", m_tape.fadeLength, 1.0f, 0.0f, 1000.0f);
		Engine::EditorField::Tooltip("両端で薄くしていく長さ");

		Engine::EditorField::Field("FollowRate", m_tape.followRate, 0.1f, 0.0f, 100.0f);
		Engine::EditorField::Tooltip("流れる位置が実際の値へ寄る速さ(1/秒)。0 ですぐ合わせる");
	}
}
