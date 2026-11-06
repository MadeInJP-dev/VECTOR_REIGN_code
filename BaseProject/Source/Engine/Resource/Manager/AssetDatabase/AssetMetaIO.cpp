#include "AssetMetaIO.h"

// メタファイルを組み立てるのでここでは JSON の実体を触る。
// プリコンパイル済みヘッダーへ置くと全翻訳単位に広がるため
#pragma warning(push, 0)
#include <nlohmannJSON/json.hpp>
#pragma warning(pop)

#include "Core/JSONHelper/JSONHelper.h"

namespace Engine::Resource::AssetMetaIO
{
	namespace
	{
		// ---- メタファイルの欄の名前 ----
		constexpr const char* KEY_VERSION		= "Version";
		constexpr const char* KEY_GUID			= "GUID";
		constexpr const char* KEY_TYPE			= "Type";
		constexpr const char* KEY_SOURCE		= "Source";
		constexpr const char* KEY_FILES			= "Files";
		constexpr const char* KEY_DEPENDENCIES	= "Dependencies";
		constexpr const char* KEY_IMPORT		= "ImportSettings";
		constexpr const char* KEY_SOURCE_HASH	= "SourceHash";

		// 欄の書いていない古いメタファイルの形式
		constexpr int LEGACY_VERSION = 1;

		/// <summary>
		/// 文字列の配列の欄を読む(配列でない・文字列でない要素は飛ばす)
		/// </summary>
		/// <param name="a_json">メタファイルの中身</param>
		/// <param name="a_key">欄の名前</param>
		/// <returns>読めた文字列の並び</returns>
		std::vector<std::string> ReadStringArray(const nlohmann::json& a_json, const char* a_key)
		{
			std::vector<std::string> _result = {};
			if (!a_json.contains(a_key) || !a_json[a_key].is_array()) return _result;

			for (const auto& _value : a_json[a_key])
			{
				if (_value.is_string()) _result.push_back(_value.get<std::string>());
			}
			return _result;
		}

		/// <summary>
		/// ファイルを丸ごと文字列で読む(書く前に、中身が同じかを比べるため)
		/// </summary>
		/// <param name="a_path">ファイルのパス</param>
		/// <param name="a_outText">読んだ中身</param>
		/// <returns>読めたら true</returns>
		bool ReadAllText(const std::filesystem::path& a_path, std::string& a_outText)
		{
			std::ifstream _ifs(a_path);
			if (!_ifs.is_open()) return false;

			a_outText.assign(std::istreambuf_iterator<char>(_ifs), std::istreambuf_iterator<char>());
			return true;
		}
	}

	std::optional<AssetMeta> Read(const std::filesystem::path& a_metaPath)
	{
		std::error_code _ec;
		if (!std::filesystem::is_regular_file(a_metaPath, _ec)) return std::nullopt;

		std::ifstream _ifs(a_metaPath);
		if (!_ifs.is_open()) return std::nullopt;

		nlohmann::json _json;
		try
		{
			_ifs >> _json;
		}
		catch (const nlohmann::json::parse_error&)
		{
			ENGINE_WARNING("[AssetMetaIO] メタファイルを読めませんでした : %s", a_metaPath.string().c_str());
			return std::nullopt;
		}
		if (!_json.is_object()) return std::nullopt;

		AssetMeta _meta = {};
		_meta.version = Core::JSONHelper::GetValue<int>(KEY_VERSION, _json, LEGACY_VERSION);
		_meta.guid.FromString(Core::JSONHelper::GetValue<std::string>(KEY_GUID, _json, Core::DEFAULT_GUID.String()));
		_meta.type = FindAssetTypeByName(Core::JSONHelper::GetValue<std::string>(KEY_TYPE, _json, GetAssetTypeName(EAssetType::Unknown)));
		_meta.sourceExtension = Core::JSONHelper::GetValue<std::string>(KEY_SOURCE, _json, "");
		_meta.files = ReadStringArray(_json, KEY_FILES);

		for (const auto& _guidStr : ReadStringArray(_json, KEY_DEPENDENCIES))
		{
			Core::GUID _guid = {};
			_guid.FromString(_guidStr);
			if (_guid.IsValid()) _meta.dependenceAssetGUIDs.push_back(_guid);
		}

		// インポート設定は中身を解釈せず、文字列のまま預かる(空のオブジェクトは「無し」と同じ)
		if (_json.contains(KEY_IMPORT) && _json[KEY_IMPORT].is_object() && !_json[KEY_IMPORT].empty())
		{
			_meta.importSettings = _json[KEY_IMPORT].dump();
		}
		_meta.sourceHash = Core::JSONHelper::GetValue<std::string>(KEY_SOURCE_HASH, _json, "");

		return _meta;
	}

	std::string ToText(const AssetMeta& a_meta)
	{
		nlohmann::json _json = nlohmann::json::object();
		_json[KEY_VERSION] = ASSET_META_VERSION;
		_json[KEY_GUID] = a_meta.guid.String();
		_json[KEY_TYPE] = GetAssetTypeName(a_meta.type);
		_json[KEY_SOURCE] = a_meta.sourceExtension;

		auto _files = nlohmann::json::array();
		for (const auto& _ext : a_meta.files) _files.push_back(_ext);
		_json[KEY_FILES] = _files;

		auto _dependencies = nlohmann::json::array();
		for (const auto& _guid : a_meta.dependenceAssetGUIDs) _dependencies.push_back(_guid.String());
		_json[KEY_DEPENDENCIES] = _dependencies;

		// 預かっている文字列が壊れていても、メタファイルごと書けなくならないよう空にする
		nlohmann::json _import = nlohmann::json::object();
		if (!a_meta.importSettings.empty())
		{
			try
			{
				_import = nlohmann::json::parse(a_meta.importSettings);
			}
			catch (const nlohmann::json::parse_error&)
			{
				ENGINE_WARNING("[AssetMetaIO] インポート設定を読めなかったので空にしました : %s", a_meta.guid.String().c_str());
				_import = nlohmann::json::object();
			}
		}
		_json[KEY_IMPORT] = _import;
		_json[KEY_SOURCE_HASH] = a_meta.sourceHash;

		return _json.dump(4);
	}

	bool Write(const std::filesystem::path& a_metaPath, const AssetMeta& a_meta)
	{
		const std::string _text = ToText(a_meta);

		// 中身が変わらないなら書かない(起動のたびに全部を書き直さない)
		std::string _current = {};
		if (ReadAllText(a_metaPath, _current) && _current == _text) return false;

		std::ofstream _ofs(a_metaPath);
		if (!_ofs.is_open())
		{
			ENGINE_WARNING("[AssetMetaIO] メタファイルを書けませんでした : %s", a_metaPath.string().c_str());
			return false;
		}
		_ofs << _text;
		return true;
	}

	std::filesystem::path MakeMetaPath(const std::string& a_basePath, const std::string& a_sourceExtension)
	{
		return std::filesystem::path(a_basePath + a_sourceExtension + META_EXTENSION);
	}

	MetaFileName ParseMetaPath(const std::filesystem::path& a_metaPath, int a_version)
	{
		std::string _path = a_metaPath.lexically_normal().generic_string();

		const std::string_view _metaExt = META_EXTENSION;
		if (_path.size() >= _metaExt.size() && std::string_view(_path).substr(_path.size() - _metaExt.size()) == _metaExt)
		{
			_path.resize(_path.size() - _metaExt.size());
		}

		MetaFileName _result = {};

		// 古い形は名前全体がベースパス(Sand.assetmeta)。
		// "stone.normal" のように名前の途中にドットがあっても切らない
		if (a_version <= LEGACY_VERSION)
		{
			_result.basePath = _path;
			return _result;
		}

		// 今の形は最後の拡張子が元ファイルのもの(stone.normal.png.assetmeta)
		const std::filesystem::path _sourcePath(_path);
		_result.sourceExtension = _sourcePath.extension().string();
		_result.basePath = _result.sourceExtension.empty()
			? _path
			: (_sourcePath.parent_path() / _sourcePath.stem()).generic_string();
		return _result;
	}

	std::string ChooseSourceExtension(EAssetType a_type, std::span<const std::string> a_extensions)
	{
		if (a_type == EAssetType::Unknown) return "";

		const AssetTypeInfo& _info = GetAssetTypeInfo(a_type);

		// 候補の並び : 独自形式でないもの(表の並び) → .oj* → .ob*
		std::vector<std::pair<std::string_view, bool>> _candidates = {};	// (拡張子, 前方一致か)
		for (std::string_view _ext : _info.extensions) _candidates.emplace_back(_ext, false);
		for (std::string_view _ext : _info.priorExtensions)
		{
			if (_ext.starts_with(".oj")) _candidates.emplace_back(_ext, true);
		}
		for (std::string_view _ext : _info.priorExtensions)
		{
			if (!_ext.starts_with(".oj")) _candidates.emplace_back(_ext, true);
		}

		for (const auto& [_candidate, _isPrefix] : _candidates)
		{
			for (const std::string& _ext : a_extensions)
			{
				const bool _isMatch = _isPrefix ? std::string_view(_ext).starts_with(_candidate) : (_ext == _candidate);
				if (_isMatch) return _ext;
			}
		}

		// 候補に無い拡張子しか持っていなければ、持っている先頭のもの
		if (!a_extensions.empty()) return a_extensions.front();

		// 何も持っていない(先回りして作る) : その種別で最初に選ばれる拡張子
		return _candidates.empty() ? "" : std::string(_candidates.front().first);
	}
}
