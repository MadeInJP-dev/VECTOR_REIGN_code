#include "Engine/Graphics/Frame/DrawSubmitter/DrawSubmitter.h"

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Graphics/Frame/DrawList/UIData.h"
#include "Engine/Graphics/Frame/DrawList/DrawList.h"

//==========================================================================================
// DrawSubmitter の UI と文字 : 画像と文字列を1枚ずつ UI の描画データへ積む
//==========================================================================================
namespace Engine::Graphics
{
	namespace
	{
		// 文字列を行へ切る : 改行(\n)で区切り、復帰(\r)は捨てる
		std::vector<std::vector<uint32_t>> SplitLines(std::string_view a_utf8Text)
		{
			std::vector<std::vector<uint32_t>> _lines = { {} };

			for (const uint32_t _codePoint : Core::String::ToCodePoints(a_utf8Text))
			{
				if (_codePoint == '\r') continue;		// 復帰は送りを持たない
				if (_codePoint == '\n')
				{
					_lines.emplace_back();
					continue;
				}
				_lines.back().push_back(_codePoint);
			}

			return _lines;
		}

		// 1行ぶんの幅(px, フォント基準サイズ)を測る
		float MeasureLine(
			Resource::Font& a_font,
			const std::vector<uint32_t>& a_line,
			float a_charSpacingInFontUnit)
		{
			float _width = 0.0f;
			uint32_t _prev = 0;

			for (const uint32_t _codePoint : a_line)
			{
				const Resource::Glyph* _pGlyph = a_font.RequestGlyph(_codePoint);
				if (_pGlyph == nullptr) continue;

				if (_prev != 0) _width += a_font.GetKerning(_prev, _codePoint);
				_width += _pGlyph->xAdvance + a_charSpacingInFontUnit;

				_prev = _codePoint;
			}

			return _width;
		}

		// 度で回す : SpriteTransform::IsPointInside と同じ向き(時計回り)
		Math::Vector2 RotateDeg(const Math::Vector2& a_value, float a_degree)
		{
			if (a_degree == 0.0f) return a_value;

			const float _rad = DirectX::XMConvertToRadians(a_degree);
			const float _cos = std::cos(_rad);
			const float _sin = std::sin(_rad);

			return {
				a_value.x * _cos - a_value.y * _sin,
				a_value.x * _sin + a_value.y * _cos
			};
		}
	}

	void DrawSubmitter::SubmitUI(const SpriteSubmitDesc& a_desc)
	{
		auto& _resourceManager = (*m_pResourceManager);

		// 読み込みが終わっていないものは、そのフレームは描かない。
		// 非同期ロード中のスロットには空の実体が入っているため、
		// ポインタのnullチェックだけでは弾けない
		if (!_resourceManager.IsReady(a_desc.texHandle)) return;

		auto* _pTex = _resourceManager.Get(a_desc.texHandle);
		if (!_pTex) return;

		// 効果のノイズ : 指定が無い・まだ届いていないときはシェーダー内のノイズで代わりにする
		// (届くまで描かないと、ディゾルブの最中にUIごと消えてしまうため)
		uint32_t _noiseTexIndex = UI_NOISE_TEX_NONE;
		if (a_desc.effect.noiseTexHandle.IsValid() && _resourceManager.IsReady(a_desc.effect.noiseTexHandle))
		{
			if (const auto* _pNoise = _resourceManager.Get(a_desc.effect.noiseTexHandle))
			{
				_noiseTexIndex = _pNoise->GetSRV().GetIndex();
			}
		}

		// サイズは呼び出し側の指定値をそのまま使う
		PushUIData(_pTex->GetSRV().GetIndex(), _noiseTexIndex, a_desc);
	}

	//------------------------------------------------------------------------------------------
	// 文字列を1文字ずつUIとして積む
	//
	// グリフの位置は pixelPos からのずれ(回転前)で組み、ずれを回してから積む。
	// クアッド自体も同じ角度で回すので、文字列全体が1枚として回る。
	// 湾曲も文字ごとに「弧の頂点からの中心のずれ」を渡すので、全部の文字が同じ1本の弧に乗る
	//------------------------------------------------------------------------------------------
	void DrawSubmitter::SubmitString(const FontSubmitDesc& a_desc)
	{
		if (a_desc.text.empty()) return;
		if (a_desc.color.a <= 0.0f) return;

		auto& _resourceManager = (*m_pResourceManager);

		// 読み込みが終わっていないものは、そのフレームは描かない
		if (!a_desc.fontHandle.IsValid()) return;
		if (!_resourceManager.IsReady(a_desc.fontHandle)) return;

		// グリフは要求された時点で焼くので、参照は書き込み可能で引く
		Resource::Font* _pFont = _resourceManager.Ref(a_desc.fontHandle);
		if (_pFont == nullptr || !_pFont->IsValid()) return;

		const float _atlasSize = static_cast<float>(_pFont->GetAtlasSize());
		if (_atlasSize <= 0.0f) return;

		// 基準サイズ(64px)で焼いたものを、出したい大きさへ縮小する
		const float _fontScale = _pFont->GetScaleForSize(a_desc.fontPixelSize);
		if (_fontScale <= 1e-6f) return;

		// 字間はピクセル指定なので、測るときはフォント基準サイズへ戻して足す
		const float _charSpacingInFontUnit = a_desc.charSpacing / _fontScale;

		const auto _lines = SplitLines(a_desc.text);

		const float _lineHeight = _pFont->GetLineHeight() * a_desc.lineSpacing;
		const float _ascent = _pFont->GetAscent();

		// ブロック全体の大きさ : ピボットを当てる基準になる
		float _blockWidth = 0.0f;
		std::vector<float> _lineWidthVec;
		_lineWidthVec.reserve(_lines.size());
		for (const auto& _line : _lines)
		{
			const float _lineWidth = MeasureLine(*_pFont, _line, _charSpacingInFontUnit);
			_lineWidthVec.push_back(_lineWidth);
			_blockWidth = std::max(_blockWidth, _lineWidth);
		}
		const float _blockHeight = _lineHeight * static_cast<float>(_lines.size());

		// ピボットはブロック全体に対して効かせる
		const Math::Vector2 _blockTopLeft = {
			-a_desc.pivot.x * _blockWidth * _fontScale,
			-a_desc.pivot.y * _blockHeight * _fontScale
		};

		// 1文字ぶんの描画命令 : 文字ごとに変わらないものはここで入れておく
		SpriteSubmitDesc _glyphDesc = {};
		_glyphDesc.texHandle = _pFont->GetAtlasTextureHandle();
		_glyphDesc.rotationDeg = a_desc.rotationDeg;
		_glyphDesc.Zlayer = a_desc.Zlayer;
		_glyphDesc.color = a_desc.color;
		_glyphDesc.pivot = { 0.0f, 0.0f };		// ずれで位置を決めているのでピボットは左上固定
		_glyphDesc.curvature = a_desc.curvature;
		_glyphDesc.pClipRect = a_desc.pClipRect;
		_glyphDesc.postEffectFlags = a_desc.postEffectFlags;
		_glyphDesc.effect = a_desc.effect;

		for (size_t _lineIndex = 0; _lineIndex < _lines.size(); ++_lineIndex)
		{
			const auto& _line = _lines[_lineIndex];

			// 行揃え : ブロック幅に対して行を寄せる
			float _lineStart = 0.0f;
			switch (a_desc.textAlign)
			{
			case ETextAlign::Center: _lineStart = (_blockWidth - _lineWidthVec[_lineIndex]) * 0.5f; break;
			case ETextAlign::Right:  _lineStart = (_blockWidth - _lineWidthVec[_lineIndex]);        break;
			case ETextAlign::Left:
			default: break;
			}

			// ベースラインは行の上端から ascent ぶん下
			const float _baselineY = _lineHeight * static_cast<float>(_lineIndex) + _ascent;

			float _penX = _lineStart;
			uint32_t _prev = 0;

			for (const uint32_t _codePoint : _line)
			{
				const Resource::Glyph* _pGlyph = _pFont->RequestGlyph(_codePoint);
				if (_pGlyph == nullptr) continue;

				if (_prev != 0) _penX += _pFont->GetKerning(_prev, _codePoint);

				if (!_pGlyph->IsEmpty())
				{
					// フォント基準サイズでの位置を出してから、まとめて縮小する
					const Math::Vector2 _localTopLeft = {
						_blockTopLeft.x + (_penX + _pGlyph->xOffset) * _fontScale,
						_blockTopLeft.y + (_baselineY + _pGlyph->yOffset) * _fontScale
					};
					const Math::Vector2 _glyphSize = {
						static_cast<float>(_pGlyph->width) * _fontScale,
						static_cast<float>(_pGlyph->height) * _fontScale
					};

					_glyphDesc.pixelPos = a_desc.pixelPos + RotateDeg(_localTopLeft, a_desc.rotationDeg);
					_glyphDesc.pixelSize = _glyphSize;
					_glyphDesc.uvOffset = {
						static_cast<float>(_pGlyph->x) / _atlasSize,
						static_cast<float>(_pGlyph->y) / _atlasSize
					};
					_glyphDesc.uvScale = {
						static_cast<float>(_pGlyph->width) / _atlasSize,
						static_cast<float>(_pGlyph->height) / _atlasSize
					};

					// この文字の中心が、弧の頂点からどれだけずれているか(回転前の px)
					_glyphDesc.curveOffsetX = a_desc.curveOffsetX + _localTopLeft.x + _glyphSize.x * 0.5f;
					_glyphDesc.curveOffsetY = a_desc.curveOffsetY + _localTopLeft.y + _glyphSize.y * 0.5f;

					SubmitUI(_glyphDesc);
				}

				_penX += _pGlyph->xAdvance + _charSpacingInFontUnit;
				_prev = _codePoint;
			}
		}
	}

	void DrawSubmitter::PushUIData(uint32_t a_texIndex, uint32_t a_noiseTexIndex, const SpriteSubmitDesc& a_desc)
	{
		// スクリーン解像度(px)
		const float _w = static_cast<float>(m_renderWidth);
		const float _h = static_cast<float>(m_renderHeight);
		if (_w <= 0.0f || _h <= 0.0f) return;

		// 回転(度→ラジアン)。回転はピクセル空間(等方)で行い、そのあとNDCへ変換する。
		// こうしないと、NDC空間(x,yで縮尺が違う)で回転させたときに斜めで画像が歪む。
		const float _rad = DirectX::XMConvertToRadians(a_desc.rotationDeg);
		const float _cos = std::cos(_rad);
		const float _sin = std::sin(_rad);

		// 半サイズ(px)と、ピボット(正規化[0,1])からクアッド中心までのオフセット(px)。
		// (0.5 - pivot) * size がクアッド中心のピボットからのずれ。
		const Math::Vector2 _halfPx = { a_desc.pixelSize.x * 0.5f, a_desc.pixelSize.y * 0.5f };
		const Math::Vector2 _pivotOffPx = {
			(0.5f - a_desc.pivot.x) * a_desc.pixelSize.x,
			(0.5f - a_desc.pivot.y) * a_desc.pixelSize.y
		};

		// クアッド頂点 q∈[-1,1] に対し、ピクセル空間での最終座標は
		//   finalPx = centerPx + q.x*axisXpx + q.y*axisYpx
		// 回転はピボットを中心に行うので、centerPx = ピボット位置 + R*ピボットオフセット。
		//
		// ベースクアッドのUVは q.x=+1 がテクスチャ右、q.y=+1 がテクスチャ上(v=0)。
		// よって未回転時、ローカル+Xは画面右(+pixelX)、ローカル+Yは画面上(-pixelY)を向く。
		// この基底(+X=右, +Y=上)を回転行列 R(θ) で回す。
		//   axisXpx = R*( halfX,      0) = ( halfX*cos, halfX*sin)
		//   axisYpx = R*(     0, -halfY) = ( halfY*sin,-halfY*cos)
		const Math::Vector2 _centerPx = {
			a_desc.pixelPos.x + (_pivotOffPx.x * _cos - _pivotOffPx.y * _sin),
			a_desc.pixelPos.y + (_pivotOffPx.x * _sin + _pivotOffPx.y * _cos)
		};
		const Math::Vector2 _axisXpx = { _halfPx.x * _cos,  _halfPx.x * _sin };
		const Math::Vector2 _axisYpx = { _halfPx.y * _sin, -_halfPx.y * _cos };

		// ピクセル(左上原点/Y下向き) → NDC(中心原点/Y上向き)。
		// 点は原点シフトあり、方向ベクトルはスケールのみ(Yは符号反転)。
		UIData _data = {};
		_data.pos   = { _centerPx.x / _w * 2.0f - 1.0f, 1.0f - _centerPx.y / _h * 2.0f };
		_data.axisX = { _axisXpx.x * 2.0f / _w, -_axisXpx.y * 2.0f / _h };
		_data.axisY = { _axisYpx.x * 2.0f / _w, -_axisYpx.y * 2.0f / _h };
		_data.uvOffset = a_desc.uvOffset;
		_data.uvScale = a_desc.uvScale;
		_data.color = Math::DX::ToVector4(a_desc.color);
		_data.layer = a_desc.Zlayer;
		_data.texIndex = a_texIndex;
		// 湾曲。
		// 曲げは「弧の頂点からのずれ(px)」で決まるので、シェーダーが px へ戻せるように
		// このクアッドの実寸(半分の大きさ)も一緒に送る。
		// NDCの基底(axisX/axisY)からは画面解像度なしにpxを復元できないため
		_data.curvature = a_desc.curvature;
		_data.curveOffsetX = a_desc.curveOffsetX;
		_data.curveOffsetY = a_desc.curveOffsetY;
		_data.curveHalfWidth = _halfPx.x;
		_data.curveHalfHeight = _halfPx.y;

		// 切り抜き。点と同じくピクセル → NDC へ直す。
		// Y は上下が入れ替わるので、ピクセルの下端(max.y)が NDC の下端(minY)になる
		if (a_desc.pClipRect)
		{
			_data.clipRect = {
				a_desc.pClipRect->min.x / _w * 2.0f - 1.0f,
				1.0f - a_desc.pClipRect->max.y / _h * 2.0f,
				a_desc.pClipRect->max.x / _w * 2.0f - 1.0f,
				1.0f - a_desc.pClipRect->min.y / _h * 2.0f
			};
		}

		_data.postEffectFlags = a_desc.postEffectFlags;

		//--------------------------------------------------------------
		// 効果(UIマテリアル)
		//
		// ノイズの座標は NDC で渡す。原点は点なので原点シフトあり、
		// 1px あたりの量は方向なので Y の向きだけ反転する(ピクセルは下向き、NDC は上向き)。
		//   noiseUV = (ndc - originNdc) * noiseUVPerNdc
		//           = (px - originPx) / noisePixel
		//--------------------------------------------------------------
		const UIEffectDesc& _effect = a_desc.effect;
		_data.effectType = _effect.effect;
		if (_effect.effect != static_cast<uint32_t>(EUIEffect::None))
		{
			_data.noiseTexIndex = a_noiseTexIndex;
			_data.effectProgress = _effect.progress;
			_data.effectOriginNdc = {
				_effect.originPixel.x / _w * 2.0f - 1.0f,
				1.0f - _effect.originPixel.y / _h * 2.0f
			};

			const float _noisePixel = std::max(_effect.noisePixel, 1.0f);
			_data.noiseUVPerNdc = {
				 (_w * 0.5f) / _noisePixel,
				-(_h * 0.5f) / _noisePixel
			};

			_data.edgeColor = Math::DX::ToVector4(_effect.edgeColor);
			_data.edgeWidth = _effect.edgeWidth;
		}

		m_pDrawLists->AddUI(_data);
	}
}
