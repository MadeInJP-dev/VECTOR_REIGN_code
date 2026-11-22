#pragma once

#include "Application/Object/UI/Core/UIBase.h"
#include "Application/Object/UI/Core/UIInteraction.h"

namespace App::Object
{
	//======================================================================================
	// 反応する UI の土台 : カーソル・キー・パッドで乗られ、押される UI はこれを継承する
	//
	// UIBase に足すのは次のもの(中身は UIInteraction)。
	//   ・乗った・押した・押し切った(IsHovered / IsPressed / IsClicked)と、触れるか(Interactable)
	//   ・乗った音・押した音
	//   ・項目移動(UINavigationGroup)の前・次・左・右の UI と、選ばれているか(IsNavFocused)
	//
	// 重なったときは手前の1つだけが反応する。触れる間は名乗り続けるので、裏の UI も塞ぐ。
	// カーソルを通したい(奥の UI を押させたい)ものは Interactable を切ること。
	//
	// 反応せずに遮るだけでよいもの(窓の裏を押させない板など)は UIElement の BlockCursor を使う。
	// 押されて何をするかは持たない(UIButton の SetOnClick や、進行役が IsClicked を見る)
	//======================================================================================
	class UISelectable : public UIBase
	{
	public:

		// 継承されるうえに Cast の行き先にもなるので、型の連鎖に載せる
		ENGINE_TYPE_CHAIN_BASE(UISelectable, UIBase);

		/// <summary>
		/// 解放処理 : 借りている音を返し、UIManager の一覧から外れる
		/// </summary>
		/// <remarks>継承先で持つ場合は、UISelectable::Release も呼ぶこと</remarks>
		void Release(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// 更新処理 : 取り合いの結果を見て押下を進め、飾りと演出を進める
		/// </summary>
		/// <remarks>継承先で持つ場合は、先頭で UISelectable::Update を呼ぶこと</remarks>
		void Update(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// アーカイブ : UIBase のぶんの後ろに、反応と項目移動を区切り "UISelectable" で書く
		/// </summary>
		/// <remarks>継承先で持つ場合は、先頭で UISelectable::Archive を呼び、自分のぶんは別の区切りに入れること</remarks>
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		// 触れる間は、反応しない UI と同じく裏の UI へカーソルを渡さない
		bool IsCursorBlocker() const override { return m_interaction.isInteractable; }

		/// <summary>
		/// カーソルについて答える(UIManager::ResolveCursor から、1フレームに1回)
		/// </summary>
		/// <remarks>答えるついでに「内側か」を自分の状態へ入れる(押下の進行が見る)。押している最中は占有を答える</remarks>
		UICursorQuery QueryCursor(Engine::GameObject::ObjectContext& a_context, const Math::Vector2* a_pCursorPos) override;

		//-----------------------------------------------------------------------
		// カーソルへの反応
		//-----------------------------------------------------------------------

		// カーソルが乗っているか(項目移動で選ばれている間も立つ)
		bool IsHovered() const { return m_interaction.isHovered; }

		// 押されている最中か(押しっぱなし)
		bool IsPressed() const { return m_interaction.isPressed; }

		// このフレームに押し切られたか(押して離した瞬間だけ true)
		bool IsClicked() const { return m_interaction.isClicked; }

		// 触れるかどうか。切ると乗っても押しても反応せず(Disabled 扱い)、裏の UI も塞がない
		bool IsInteractable() const { return m_interaction.isInteractable; }
		void SetInteractable(bool a_isInteractable) { m_interaction.isInteractable = a_isInteractable; }

		//-----------------------------------------------------------------------
		// 項目移動(キー・パッドで UI を順に選ぶ)
		//
		// 前・次(上下)と左・右の UI を GUID で持って保存する。実際に選択を動かすのは UINavigationGroup
		//-----------------------------------------------------------------------

		// 項目移動で選ばれているか(IsHovered も立つ)
		bool IsNavFocused() const { return m_interaction.isNavFocused; }

		// 前・次の UI の GUID(空なら無し)
		const Core::GUID& GetNavPrevGUID() const { return m_interaction.navPrevGUID; }
		const Core::GUID& GetNavNextGUID() const { return m_interaction.navNextGUID; }

		// 前・次の UI を指し直す
		void SetNavPrevGUID(const Core::GUID& a_guid) { m_interaction.navPrevGUID = a_guid; }
		void SetNavNextGUID(const Core::GUID& a_guid) { m_interaction.navNextGUID = a_guid; }

		// 前・次の UI を引く : 指していない・シーンに無い・反応する UI でないなら nullptr
		UISelectable* FindNavPrev(const Engine::GameObject::ObjectContext& a_context) const;
		UISelectable* FindNavNext(const Engine::GameObject::ObjectContext& a_context) const;

		// 左・右の UI の GUID(空なら左は前・右は次へ移る)
		const Core::GUID& GetNavLeftGUID() const { return m_interaction.navLeftGUID; }
		const Core::GUID& GetNavRightGUID() const { return m_interaction.navRightGUID; }

		// 左・右の UI を引く : 指していない・シーンに無い・反応する UI でないなら nullptr
		UISelectable* FindNavLeft(const Engine::GameObject::ObjectContext& a_context) const;
		UISelectable* FindNavRight(const Engine::GameObject::ObjectContext& a_context) const;

		/// <summary>
		/// GUID からシーンの反応する UI を引く
		/// </summary>
		/// <returns>見つからない・反応しない UI(UIElement など)なら nullptr</returns>
		static UISelectable* FindSelectable(const Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_guid);

	protected:

		// 自分の状態(Normal / Hovered / Pressed / Disabled)
		Decoration::EUIState GetSelfUIState() const override { return m_interaction.GetState(); }

		// インスペクター : 反応と項目移動(UISelectableInspector.cpp)
		void DrawSelectableInspector(Engine::GameObject::ObjectContext& a_context) override;

	private:

		// インスペクター : カーソルへの反応(判定の範囲の表示を含む)
		void DrawInteractionInspector(Engine::GameObject::ObjectContext& a_context);

		// インスペクター : 項目移動の前・次(指した相手の向かい側もつなぐ)
		void DrawNavigationInspector(Engine::GameObject::ObjectContext& a_context);

	private:

		// カーソルへの反応と項目移動(設定は保存される)
		UIInteraction m_interaction = {};
	};
}
