#pragma once

#include "Engine/Input/InputDevice/Axis/InputAxisBase.h"

namespace Engine::Input
{
	/// <summary>
	/// XInputを使用したコントローラー軸制御
	/// </summary>
	/// <remarks>
	/// 値は -1〜1。遊び(デッドゾーン)の内側は 0 にし、外側を 0〜1 へ広げ直す。
	/// コントローラーの状態は InputDeviceManager が1フレーム1回読んだものを見る
	/// </remarks>
	class InputAxisForXInput : public InputAxisBase
	{
	public:

		/// <summary>a_userIndex : 何番のコントローラーか(0〜3) / a_isLeft : 左スティックか</summary>
		InputAxisForXInput(UINT a_userIndex,bool a_isLeft) 
		{
			m_userIndex = a_userIndex;
			m_isLeft = a_isLeft;
		};

		/// <summary>フレームの移動量を使って、軸の入力状況を更新</summary>
		void Update(InputContext& a_inputContext) override;

		/// <summary>
		/// 十字キーもこの軸として読むか
		/// </summary>
		/// <remarks>
		/// UI の項目移動のように、スティックでも十字キーでも同じ向きを出したいとき用。
		/// 十字キーが押されている間はスティックより優先する(値は -1 / 0 / 1)
		/// </remarks>
		void SetUseDPad(bool a_isUse) { m_isUseDPad = a_isUse; }

		/// <summary>上下を反転するか(視点の上下反転。十字キーには掛けない)</summary>
		void SetInvertY(bool a_isInvert) { m_isInvertY = a_isInvert; }

	private:
		// 左かどうか
		bool m_isLeft = false;

		// 十字キーも読むか
		bool m_isUseDPad = false;

		// 上下を反転するか
		bool m_isInvertY = false;

		UINT m_userIndex = 0;
	};
}