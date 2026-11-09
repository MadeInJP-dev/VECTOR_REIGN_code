#include "ShaderIO.h"
#include "Importer/Rasterizer/RasterizerImport.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

namespace Engine::Resource::ShaderIO
{
	namespace
	{
		/// <summary>
		/// 読み込みの共通部分 : コンパイルの引数を決めて中身を作る
		/// </summary>
		/// <param name="a_path">ファイルパス</param>
		/// <param name="a_setting">コンパイルの引数(空なら既定)</param>
		/// <param name="a_version">シェーダーモデル</param>
		/// <param name="a_forceStage">段を決め打つとき(ライブラリなど)。Unknown ならファイルから決める</param>
		/// <returns>読んだシェーダー</returns>
		Shader ReadInternal(const std::string& a_path, std::vector<LPCWSTR> a_setting, const wchar_t* a_version, EShaderStage a_forceStage)
		{
			std::vector<LPCWSTR> _setting = {};
			if (a_setting.empty())
			{
				_setting = {
					L"-I", L"Asset\\Shader\\Common",
					L"-I", L"Asset\\Shader\\Common\\Lighting",
					L"-I", L"Asset\\Shader\\Common\\Math",
					L"-I", L"Asset\\Shader\\Common\\RootParameters",
					L"-I", L"Asset\\Shader\\Common\\Shape",
					L"-Zi",
					L"-Qembed_debug"
				};
			}
			else
			{
				_setting = a_setting;
			}

			Shader _shader = {};
			_shader.SetCompiled(a_path, RequestShader(a_path, a_version, _setting, a_forceStage), a_forceStage);
			return _shader;
		}
	}

	Shader Read(const std::string& a_path, std::vector<LPCWSTR> a_setting, const wchar_t* a_version)
	{
		return ReadInternal(a_path, std::move(a_setting), a_version, EShaderStage::Unknown);
	}

	Shader ReadLibrary(const std::string& a_path, std::vector<LPCWSTR> a_setting, const wchar_t* a_version)
	{
		return ReadInternal(a_path, std::move(a_setting), a_version, EShaderStage::Lib);
	}

	Handle<Shader> Load(ResourceManager& a_resourceManager, const std::string& a_path)
	{
		// アセットデータベースに登録されているシェーダーのみ読み込む
		auto _guid = a_resourceManager.RefAssetDatabase().GetGUIDFromFilePath(a_path);
		if (_guid != Core::DEFAULT_GUID)
		{
			auto _shader = Read(a_path);
			return a_resourceManager.AddResourceAndGUID(std::move(_shader), _guid);
		}

		ENGINE_LOG("シェーダーの読み込みに失敗しました : %s",a_path.c_str());
		return Handle<Shader>();
	}
}
