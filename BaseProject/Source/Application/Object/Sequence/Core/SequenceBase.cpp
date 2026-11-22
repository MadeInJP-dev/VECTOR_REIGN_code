#include "SequenceBase.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/ECS/World/World.h"
#include "Engine/MainEngine.h"
#include "Engine/Input/InputManager/InputManager.h"
#include "Engine/GameObject/ObjectManager/ObjectManager.h"

#include "Application/Object/UI/Manager/UIManager.h"

namespace App::Object
{
	//======================================================================================
	// 更新
	//======================================================================================
	void SequenceBase::Update(Engine::GameObject::ObjectContext& a_context)
	{
		// ボタンへの差し込み : シーンのオブジェクトは読み込みの時点でそろっているので、最初の更新で1回だけ
		if (!m_isBound && a_context.pObjectManager)
		{
			m_isBound = true;
			BindButtons(a_context);
		}

		UpdateBack(a_context);
	}

	//======================================================================================
	// 戻る : パネル → 継承先の順
	//--------------------------------------------------------------------------------------
	// 1回押して閉じるのは1つだけ。重なっている一番上のパネル(戻るで閉じる UIScreen)から閉じ、
	// 閉じるものが無いときだけ継承先の戻る(セレクトからトップへ・ホームへ戻る など)を行う
	//======================================================================================
	void SequenceBase::UpdateBack(Engine::GameObject::ObjectContext& a_context)
	{
		bool _isBack = m_isBackRequested;
		m_isBackRequested = false;

		// エディター操作中・文字入力中はキーを受けない
		if (a_context.pServices && a_context.pServices->pInputManager)
		{
			const auto& _input = *a_context.pServices->pInputManager;
			if (_input.IsGameInputEnable() && _input.IsPress(GetBackAction())) _isBack = true;
		}

		if (!_isBack || m_isLeaving || !IsBackEnabled()) return;

		if (a_context.pWorld && a_context.pWorld->HasResource<UIManager>()
			&& a_context.pWorld->RefResource<UIManager>().Back())
		{
			return;
		}

		OnBack(a_context);
	}

	bool SequenceBase::CanGoBack(const Engine::GameObject::ObjectContext& a_context) const
	{
		if (m_isLeaving || !IsBackEnabled()) return false;

		if (a_context.pWorld && a_context.pWorld->HasResource<UIManager>()
			&& a_context.pWorld->GetResource<UIManager>().CanBack())
		{
			return true;
		}

		return HasBackTarget(a_context);
	}

	Engine::GameObject::ObjectContext& SequenceBase::RefContext() const
	{
		return RefObjectManager()->RefObjectContext();
	}

	//======================================================================================
	// ボタンへの差し込み
	//======================================================================================
	UIButton* SequenceBase::BindButton(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_guid, const char* a_label, std::function<void()> a_onClick)
	{
		if (!a_guid.IsValid()) return nullptr;

		Picker::CheckFound<UIButton>(a_context.pObjectManager, a_guid, GetEditorName(), a_label);

		// ボタンは同じシーンに居るので、差し込む処理が掴む this も同じ寿命で尽きる
		UIButton* _pButton = Picker::Find<UIButton>(a_context.pObjectManager, a_guid);
		if (_pButton) _pButton->SetOnClick(std::move(a_onClick));
		return _pButton;
	}

	//======================================================================================
	// 離れる予約
	//======================================================================================
	bool SequenceBase::ReserveScene(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_sceneGUID, Engine::Scene::ESceneChangeType a_type, const char* a_label)
	{
		// 連打で何度も積まないようにする
		if (m_isLeaving) return false;

		if (a_type != Engine::Scene::ESceneChangeType::Pop && !a_sceneGUID.IsValid())
		{
			ENGINE_WARNING("[%s] %s のシーンが設定されていません", GetEditorName(), a_label);
			return false;
		}
		if (!a_context.pServices || !a_context.pServices->pSceneManager) return false;

		// 重ねる(Push)ときはこのシーンが残り、上が外れれば続きから動くので、離れたことにしない
		if (a_type != Engine::Scene::ESceneChangeType::Push) m_isLeaving = true;

		a_context.pServices->pSceneManager->ReserveChangeScene(a_sceneGUID, a_type);
		return true;
	}

	bool SequenceBase::ReserveQuitGame(Engine::GameObject::ObjectContext& a_context)
	{
		if (m_isLeaving) return false;
		if (!a_context.pServices || !a_context.pServices->pMainEngine) return false;

		m_isLeaving = true;
		a_context.pServices->pMainEngine->ReserveQuit();
		return true;
	}
}
