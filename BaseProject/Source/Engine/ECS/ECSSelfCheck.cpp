#include "ECSSelfCheck.h"

#include "Engine/ECS/ECSEngine.h"
#include "Engine/ECS/World/World.h"
#include "Engine/ECS/World/Profile/ECSWorldProfiler.h"

namespace
{
	struct SelfCheckValue
	{
		int value = 1;
	};

	struct SelfCheckAdded
	{
		float value = 2.0f;
	};

	// 解放フックを持つコンポーネント(音のハンドルなどの代わり)
	struct SelfCheckBorrowed
	{
		int handle = 0;
	};

	int s_releaseCount = 0;
	uint32_t s_taskEntityCount = 0;
	uint32_t s_failureCount = 0;
}

template<>
struct Engine::ECS::ComponentTraits<SelfCheckBorrowed>
{
	static void Release(void* a_pData, const Engine::ECS::EngineServices& /*a_services*/)
	{
		static_cast<SelfCheckBorrowed*>(a_pData)->handle = 0;
		++s_releaseCount;
	}
};

namespace Engine::ECS
{
	namespace
	{
		// 確認用の型の番号
		struct SelfCheckTypeIDs
		{
			ComponentTypeID value = 0;
			ComponentTypeID added = 0;
			ComponentTypeID borrowed = 0;
		};

		void Expect(bool a_isOk, const char* a_message)
		{
			if (a_isOk) return;

			// Release の ENGINE_ERRLOG は止まらないので、ファイルにも残す
			++s_failureCount;
			AppendECSProfileLog(std::string("[NG] ") + a_message);
			ENGINE_ERRLOG(false, "[ECS SelfCheck] %s", a_message);
		}

		template<typename Comp>
		Comp* RefComp(EntityStorage& a_storage, const Entity& a_entity, ComponentTypeID a_typeID)
		{
			return reinterpret_cast<Comp*>(a_storage.RefComponent(a_entity, a_typeID));
		}

		Signature MakeSignature(std::initializer_list<ComponentTypeID> a_typeIDs)
		{
			Signature _sig = {};
			for (ComponentTypeID _typeID : a_typeIDs)
			{
				_sig.set(_typeID);
			}
			return _sig;
		}

		// 削除 : 消えた ID は引けず、末尾から詰められた相手の住所が正しい
		void CheckDestroy(EntityStorage& a_storage, const SelfCheckTypeIDs& a_ids)
		{
			const Signature _sig = MakeSignature({ a_ids.value });

			const Entity _first = a_storage.Create(_sig);
			const Entity _second = a_storage.Create(_sig);
			const Entity _third = a_storage.Create(_sig);
			RefComp<SelfCheckValue>(a_storage, _second, a_ids.value)->value = 20;
			RefComp<SelfCheckValue>(a_storage, _third, a_ids.value)->value = 30;

			a_storage.Destroy(_first);

			Expect(!a_storage.IsAlive(_first), "消したエンティティが生きている");
			Expect(a_storage.GetLocation(_first).pChunk == nullptr, "消した ID で住所が引ける");
			Expect(RefComp<SelfCheckValue>(a_storage, _second, a_ids.value)->value == 20, "削除で別のエンティティの値が変わった");
			Expect(RefComp<SelfCheckValue>(a_storage, _third, a_ids.value)->value == 30, "末尾から詰めた相手の値が引けない");

			a_storage.Destroy(_second);
			a_storage.Destroy(_third);
		}

		// 引っ越し : 残るものは値も借り物もそのまま、外すものだけ返す
		void CheckMove(EntityStorage& a_storage, const SelfCheckTypeIDs& a_ids)
		{
			const Signature _baseSig = MakeSignature({ a_ids.value, a_ids.borrowed });
			const Signature _addedSig = MakeSignature({ a_ids.value, a_ids.borrowed, a_ids.added });
			const Signature _removedSig = MakeSignature({ a_ids.value, a_ids.added });

			const Entity _mover = a_storage.Create(_baseSig);
			const Entity _neighbor = a_storage.Create(_baseSig);
			RefComp<SelfCheckValue>(a_storage, _mover, a_ids.value)->value = 7;
			RefComp<SelfCheckBorrowed>(a_storage, _mover, a_ids.borrowed)->handle = 5;
			RefComp<SelfCheckValue>(a_storage, _neighbor, a_ids.value)->value = 8;
			RefComp<SelfCheckBorrowed>(a_storage, _neighbor, a_ids.borrowed)->handle = 6;

			// 付け足す : 誰も返さない
			s_releaseCount = 0;
			a_storage.Move(_mover, _addedSig, {}, false);
			Expect(s_releaseCount == 0, "引っ越し先へ残るものまで返却された");
			Expect(RefComp<SelfCheckValue>(a_storage, _mover, a_ids.value)->value == 7, "引っ越しで値が引き継がれていない");
			Expect(RefComp<SelfCheckBorrowed>(a_storage, _mover, a_ids.borrowed)->handle == 5, "引っ越しで借り物が引き継がれていない");
			Expect(RefComp<SelfCheckAdded>(a_storage, _mover, a_ids.added)->value == 2.0f, "増えたコンポーネントが既定値で構築されていない");
			Expect(RefComp<SelfCheckValue>(a_storage, _neighbor, a_ids.value)->value == 8, "引っ越しで隣の住所が壊れた");
			Expect(RefComp<SelfCheckBorrowed>(a_storage, _neighbor, a_ids.borrowed)->handle == 6, "引っ越しで隣の借り物が壊れた");

			// 外す : 外したものだけ返す
			s_releaseCount = 0;
			a_storage.Move(_mover, _removedSig, {}, false);
			Expect(s_releaseCount == 1, "外すコンポーネントが返却されていない");
			Expect(a_storage.RefComponent(_mover, a_ids.borrowed) == nullptr, "外したコンポーネントが引ける");
			Expect(RefComp<SelfCheckValue>(a_storage, _mover, a_ids.value)->value == 7, "外したときに残りの値が変わった");

			// 同じ構成へ初期値で上書き : 動かず、上書きされる分だけ返す
			const SelfCheckBorrowed _initValue = { 99 };
			const uint8_t* _pInitBytes = reinterpret_cast<const uint8_t*>(&_initValue);
			ComponentDataMap _initData = {};
			_initData[a_ids.borrowed] = std::vector<uint8_t>(_pInitBytes, _pInitBytes + sizeof(_initValue));

			s_releaseCount = 0;
			a_storage.Move(_neighbor, _baseSig, _initData, false);
			Expect(s_releaseCount == 1, "上書きされるものが返却されていない");
			Expect(RefComp<SelfCheckBorrowed>(a_storage, _neighbor, a_ids.borrowed)->handle == 99, "初期値で上書きされていない");

			// 初期化のやり直し : 全部返させて、空のハンドルが引き継がれる
			s_releaseCount = 0;
			a_storage.Move(_neighbor, _addedSig, {}, true);
			Expect(s_releaseCount == 1, "初期化のやり直しで返却されていない");
			Expect(RefComp<SelfCheckBorrowed>(a_storage, _neighbor, a_ids.borrowed)->handle == 0, "返却したハンドルが空になっていない");

			a_storage.Destroy(_mover);
			a_storage.Destroy(_neighbor);
		}

		// クエリのキャッシュ : 後から増えたアーキタイプも拾う
		void CheckQueryCache(ECSEngine& a_ecs, const SelfCheckTypeIDs& a_ids)
		{
			const EngineServices _services = {};
			const std::unique_ptr<World> _upWorld = a_ecs.CreateWorld(_services);
			World& _world = *_upWorld;

			_world.ActiveTask<const SelfCheckValue>(
				ESystemPhase::Update,
				"SelfCheckTask",
				[](Chunk* /*a_pChunk*/, uint32_t a_count, const SystemContext& /*a_ctx*/, const SelfCheckValue* /*a_valueArray*/)
				{
					s_taskEntityCount += a_count;
				}
			);

			_world.CreateEntity(MakeSignature({ a_ids.value }));
			_world.BeginFrame();

			s_taskEntityCount = 0;
			_world.RunSystem(ESystemPhase::Update, 0.0f);
			Expect(s_taskEntityCount == 1, "クエリの結果が合わない");

			// 生まれたエンティティは BeginFrame で Active へ進んでから対象になる
			_world.CreateEntity(MakeSignature({ a_ids.value, a_ids.added }));
			_world.BeginFrame();

			s_taskEntityCount = 0;
			_world.RunSystem(ESystemPhase::Update, 0.0f);
			Expect(s_taskEntityCount == 2, "後から増えたアーキタイプをクエリが拾っていない");

			_world.Release();
		}
	}

	void RunSelfCheck()
	{
		s_failureCount = 0;

		// 確認用の ECSEngine。関数を抜けると型ごとの番号も未登録へ戻る
		ECSEngine _ecs;
		ComponentMetaRegistry& _registry = _ecs.RefComponentRegistry();

		SelfCheckTypeIDs _ids = {};
		_ids.value = _registry.RegisterType<SelfCheckValue>("SelfCheckValue");
		_ids.added = _registry.RegisterType<SelfCheckAdded>("SelfCheckAdded");
		_ids.borrowed = _registry.RegisterType<SelfCheckBorrowed>("SelfCheckBorrowed");

		{
			const EngineServices _services = {};
			EntityStorage _storage;
			_storage.Init(&_registry, &_services);

			CheckDestroy(_storage, _ids);
			CheckMove(_storage, _ids);
		}

		CheckQueryCache(_ecs, _ids);

		AppendECSProfileLog(s_failureCount == 0
			? std::string("基盤の確認 : 合格")
			: "基盤の確認 : 不合格 " + std::to_string(s_failureCount) + " 件");
	}
}
