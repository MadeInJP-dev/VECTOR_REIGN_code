#include "AnimatorAsset.h"

#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

namespace Engine::Resource
{
	//======================================================================================
	// ノードのArchive
	//======================================================================================
	void AnimatorNode::Archive(Persistence::Archive& a_arch)
	{
		// 共通の「つなぎ情報」(名前・座標・各種ID)
		ArchiveTopology(a_arch);

		// Animator固有: 再生アニメ情報
		a_arch.Field("animID", animID);
		a_arch.Field("speed", speed);
		a_arch.Field("isLoop", isLoop);
		a_arch.Field("additiveWeight", additiveWeight);
	}

	//======================================================================================
	// 加算ポーズ用ボーン定義のArchive
	//======================================================================================
	void AdditiveBoneDef::Archive(Persistence::Archive& a_arch)
	{
		a_arch.StringField("nodeName", nodeName);
		a_arch.Field("share", share);
		a_arch.Field("axisScale", axisScale);
		a_arch.Field("channel", channel);

		// ハッシュは保存せず、名前から張り直す(モデル差し替えに強くするため)
		if (a_arch.IsLoading())
		{
			nodeNameHash = Core::String::ToHash(nodeName);
		}
	}

	//======================================================================================
	// 保存・読み込み(読み書きは AnimatorAssetIO)
	//======================================================================================
	void AnimatorAsset::Archive(Persistence::Archive& a_arch)
	{
		// Animator固有ヘッダ
		a_arch.Field("m_name", m_name);
		a_arch.Field("m_modelGUID", m_modelGUID);

		// グラフ本体(ノード・矢印・パラメータ・既定開始)
		if (a_arch.IsLoading())
		{
			m_graph.LoadGraph(a_arch);
		}
		else
		{
			m_graph.SaveGraph(a_arch);
		}

		// 加算ポーズのボーン定義
		ArchiveAdditiveBones(a_arch);

		// 復元した座標はエディターが読み込み回数の変化を見て反映する
		if (a_arch.IsLoading()) ++m_loadCount;
	}

	void AnimatorAsset::SyncAnimationIDs(const ResourceManager& a_resourceManager)
	{
		// 各ノードの再生アニメ参照(playAnimData)からGUIDを取り出しておく
		auto* _pModel = a_resourceManager.Get(m_modelHandle);
		if (!_pModel) return;

		for (auto& [_hash, _node] : m_graph.Nodes())
		{
			_node.animID = _pModel->GetAnimationIDFromHandle(_node.playAnimData);
		}
	}

	//======================================================================================
	// 加算ポーズ用ボーン定義のシリアライズ
	//======================================================================================
	void AnimatorAsset::ArchiveAdditiveBones(Persistence::Archive& a_arch)
	{
		size_t _size = m_additiveBones.size();
		if (a_arch.BeginArray("AdditiveBones", _size))
		{
			// ロード時は読み取った要素数に合わせる
			if (a_arch.IsLoading()) m_additiveBones.resize(_size);

			for (size_t _i = 0; _i < _size; ++_i)
			{
				if (a_arch.BeginObject(_i))
				{
					m_additiveBones[_i].Archive(a_arch);
					a_arch.EndObject();
				}
			}
			a_arch.EndArray();
		}
		else if (a_arch.IsLoading())
		{
			// 加算ポーズ導入前に保存されたアセットにはこの項目が無い
			m_additiveBones.clear();
		}
	}

	//======================================================================================
	// 参照の解決
	//======================================================================================
	void AnimatorAsset::ResolveReferences(ResourceManager& a_resourceManager)
	{
		m_modelHandle = a_resourceManager.LoadImmediate<Model>(m_modelGUID);

		// モデルから各ノードの再生アニメ参照を復元(GUID → ハンドル)
		auto* _pModel = a_resourceManager.Get(m_modelHandle);
		if (!_pModel) return;

		for (auto& [_hash, _node] : m_graph.Nodes())
		{
			_node.playAnimData = _pModel->GetAnimationHandleFromID(_node.animID);
		}
	}

	void AnimatorAsset::Release()
	{
		m_graph.Clear();
		m_name.clear();
		m_modelGUID = Core::DEFAULT_GUID;
		m_modelHandle = {};
		m_additiveBones.clear();
	}
}
