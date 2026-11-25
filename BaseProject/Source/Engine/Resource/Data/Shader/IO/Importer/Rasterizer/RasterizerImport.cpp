#include "RasterizerImport.h"
#include "Engine/Resource/Data/Shader/IO/DXCCompiler/DXCCompiler.h"

// CD3DX12_* のヘルパーと、シェーダーのリフレクションはここだけで使う。
// プリコンパイル済みヘッダーへ置くと全翻訳単位に広がるため
#pragma warning(push, 0)
#include "d3dx12.h"
#include <d3dcompiler.h>
#include <d3d12shader.h>
#pragma warning(pop)

namespace
{
	namespace fs = std::filesystem;
	using Engine::Resource::EShaderStage;

	//======================================================================================
	// .cso を作り直す必要があるか
	//
	// ここに挙げたディレクトリ配下の .hlsli が1つでも .cso より新しければ、
	// その .hlsli を実際に include しているかに関わらず再コンパイルする。
	// (どのシェーダーがどのヘッダーに依存しているかを持っていないので、
	//  取りこぼすくらいなら余分に焼き直す方に倒している)
	//======================================================================================
	bool IsCsoOutdated(const fs::path& a_hlslPath, const fs::path& a_csoPath, const std::string& a_fileName)
	{
		// CSOが存在しない場合は絶対コンパイルが必要
		if (!fs::exists(a_csoPath)) return true;
		if (!fs::exists(a_hlslPath)) return false;

		// .hlsl 自体のタイムスタンプを取得
		auto _hlslTime = fs::last_write_time(a_hlslPath);

		// インクルードディレクトリ内の最新の .hlsli のタイムスタンプを取得。
		// シェーダーはすべて Common(共有ヘッダー)と Source(各パス)の下にあるので、
		// この2つでツリー全体を覆える。
		auto _newestHlsliTime = fs::file_time_type::min();
		std::vector<fs::path> _includeDirs = {
			"Asset\\Shader\\Common",
			"Asset\\Shader\\Source"
		};

		for (const auto& _dir : _includeDirs)
		{
			if (!fs::exists(_dir)) continue;
			for (const auto& _entry : fs::recursive_directory_iterator(_dir))
			{
				if (_entry.is_regular_file() && _entry.path().extension() == ".hlsli")
				{
					auto _time = fs::last_write_time(_entry);
					if (_time > _newestHlsliTime)
					{
						_newestHlsliTime = _time;
					}
				}
			}
		}

		// 比較するタイムスタンプを決定（.hlsl と最新の .hlsli で新しい方）
		auto _targetTime = std::max(_hlslTime, _newestHlsliTime);
		auto _csoTime = fs::last_write_time(a_csoPath);

		if (_targetTime <= _csoTime) return false;

		// HLSL または 依存する hlsli の方が新しければ再コンパイル
		ENGINE_LOG("シェーダー（またはヘッダー）の更新を検知。再コンパイルします: %s", a_fileName.c_str());
		return true;
	}

	//======================================================================================
	// シェーダーの種類を決める。
	//
	// 優先順位は 明示指定 → ファイル名のサフィックス → 既存CSOのリフレクション。
	//
	// サフィックスだけに頼ってはいけない。
	// Skinning / TAA / DeferredLightingShader のように "CS" で終わらないコンピュートシェーダーが多く、
	// 推論に失敗すると ps_6_5 / main でコンパイルしにいって
	// "missing entry point definition" で失敗する。
	// 再コンパイル時は必ず古いCSOが残っているので、そこから本当のステージを読み取れる。
	//======================================================================================
	EShaderStage ResolveStage(EShaderStage a_forceStage, const std::string& a_fileName, const fs::path& a_hlslPath)
	{
		EShaderStage _stage = a_forceStage;

		if (_stage == EShaderStage::Unknown && a_fileName.length() >= 2)
		{
			std::string _suffix = a_fileName.substr(a_fileName.length() - 2);
			if (_suffix == "MS")		_stage = EShaderStage::MS;
			else if (_suffix == "AS")	_stage = EShaderStage::AS;
			else if (_suffix == "VS")	_stage = EShaderStage::VS;
			else if (_suffix == "PS")	_stage = EShaderStage::PS;
			else if (_suffix == "CS")	_stage = EShaderStage::CS;
			else if (_suffix == "LB")	_stage = EShaderStage::Lib;
		}

		if (_stage == EShaderStage::Unknown && fs::exists(a_hlslPath))
		{
			// ソースを直接見てエントリーポイント名から判別する。
			// このプロジェクトのシェーダーは MSMain / ASMain / VSMain / PSMain / CSMain で統一されている。
			std::ifstream _srcFile(a_hlslPath, std::ios::binary);
			if (_srcFile.is_open())
			{
				std::string _src(
					(std::istreambuf_iterator<char>(_srcFile)),
					std::istreambuf_iterator<char>()
				);

				if (_src.find("MSMain") != std::string::npos)		_stage = EShaderStage::MS;
				else if (_src.find("ASMain") != std::string::npos)	_stage = EShaderStage::AS;
				else if (_src.find("CSMain") != std::string::npos)	_stage = EShaderStage::CS;
				else if (_src.find("VSMain") != std::string::npos)	_stage = EShaderStage::VS;
				else if (_src.find("PSMain") != std::string::npos)	_stage = EShaderStage::PS;
			}
		}

		return _stage;
	}

	// ステージからプロファイルとエントリーポイントを決める
	void GetProfileAndEntryPoint(
		EShaderStage a_stage,
		const wchar_t* a_profileVersion,
		const std::string& a_path,
		std::wstring& a_outProfile,
		std::wstring& a_outEntryPoint)
	{
		a_outProfile = L"ps_6_5";	// デフォルト
		a_outEntryPoint = L"main";

		switch (a_stage)
		{
		case EShaderStage::MS:	a_outProfile = std::wstring(L"ms_") + a_profileVersion;	a_outEntryPoint = L"MSMain";	break;
		case EShaderStage::AS:	a_outProfile = std::wstring(L"as_") + a_profileVersion;	a_outEntryPoint = L"ASMain";	break;
		case EShaderStage::VS:	a_outProfile = std::wstring(L"vs_") + a_profileVersion;	a_outEntryPoint = L"VSMain";	break;
		case EShaderStage::PS:	a_outProfile = std::wstring(L"ps_") + a_profileVersion;	a_outEntryPoint = L"PSMain";	break;
		case EShaderStage::CS:	a_outProfile = std::wstring(L"cs_") + a_profileVersion;	a_outEntryPoint = L"CSMain";	break;
		case EShaderStage::Lib:	a_outProfile = std::wstring(L"lib_") + a_profileVersion;	a_outEntryPoint = L"";			break;
		default:
			ENGINE_ERRLOG(false, "シェーダーステージを判別できませんでした : %s", a_path.c_str());
			break;
		}
	}

	// コンパイル結果を .cso としてファイルに保存
	void SaveCso(const fs::path& a_csoPath, IDxcBlob* a_pCompiled)
	{
		std::ofstream _outFile(a_csoPath, std::ios::binary);
		if (_outFile.is_open())
		{
			_outFile.write(
				reinterpret_cast<const char*>(a_pCompiled->GetBufferPointer()),
				a_pCompiled->GetBufferSize()
			);
			_outFile.close();
			ENGINE_LOG("CSOキャッシュを作成しました: %s", a_csoPath.string().c_str());
		}
		else
		{
			ENGINE_ERRLOG(false, "CSOファイルの保存に失敗: %s", a_csoPath.string().c_str());
		}
	}

	ComPtr<ID3DBlob> CopyToD3DBlob(IDxcBlob* a_pCompiled)
	{
		// DXCが返す IDxcBlob は ID3DBlob と互換性がないため、
		// IDxcBlob の中身を ID3DBlob としてメモリにコピーして返す
		ComPtr<ID3DBlob> _finalBlob;
		D3DCreateBlob(a_pCompiled->GetBufferSize(), &_finalBlob);
		memcpy(_finalBlob->GetBufferPointer(), a_pCompiled->GetBufferPointer(), a_pCompiled->GetBufferSize());

		return _finalBlob;
	}
}

ComPtr<ID3DBlob> Engine::Resource::RequestShader(
	const std::string& a_path,
	const wchar_t* a_profileVersion,
	std::vector<LPCWSTR> a_setting,
	EShaderStage a_forceStage
)
{
	// パスの正規化（.hlsl と .cso の両方のパスを割り出す）
	fs::path _inputPath(a_path);
	fs::path _hlslPath = _inputPath;
	fs::path _csoPath = _inputPath;

	_hlslPath.replace_extension(".hlsl");
	_csoPath.replace_extension(".cso");

	std::string _fileName = _inputPath.stem().string();

	// CSOが最新なら、そのままロードして返す
	if (!IsCsoOutdated(_hlslPath, _csoPath, _fileName) && fs::exists(_csoPath))
	{
		ComPtr<ID3DBlob> _cpBlob;
		std::wstring _wstrCso = Core::String::ToWideString(_csoPath.string());

		if (SUCCEEDED(D3DReadFileToBlob(_wstrCso.c_str(), &_cpBlob)))
		{
			return _cpBlob;
		}
		// 読み込みに失敗した場合は念のためコンパイルにフォールバック
		ENGINE_LOG("シェーダーの読み込みに失敗。再コンパイルします: %s", _fileName.c_str());
	}

	// ==========================================
	// DXCによるコンパイル処理

	// HLSLチェック
	if (!fs::exists(_hlslPath))
	{
		ENGINE_ERRLOG(false,"HLSL,CSOファイルがともに見つかりません : %s",a_path.c_str());
		return nullptr;
	}

	// シェーダーの種類を決める(優先順位は ResolveStage の頭)
	const EShaderStage _stage = ResolveStage(a_forceStage, _fileName, _hlslPath);

	std::wstring _profile = {};
	std::wstring _entryPoint = {};
	GetProfileAndEntryPoint(_stage, a_profileVersion, a_path, _profile, _entryPoint);

	// コンパイル引数の設定
	std::vector<LPCWSTR> _args = {};
	if(a_setting.empty())
	{
		_args = {
			L"-I", L"Asset\\Shader\\Common", // 共通ヘッダーのインクルードパス
			L"-Zi",                          // デバッグ情報
			L"-Qembed_debug"                 // PDB埋め込み
		};
	}
	else
	{
		_args = a_setting;
	}

	// シェーダー自身のディレクトリを必ずインクルードパスに追加する。
	// 同じフォルダに置いた .hlsli を、相対パスなしで include できるようにするため。
	// 文字列の実体は _args が指すのでコンパイル完了まで生かしておく。
	std::wstring _selfDir = Core::String::ToWideString(_hlslPath.parent_path().string());
	if (!_selfDir.empty())
	{
		_args.push_back(L"-I");
		_args.push_back(_selfDir.c_str());
	}

	// 前に作った DXCコンパイラの呼び出し
	auto _compiledBlob = Engine::Resource::Compiler::ShaderCompile(
		_hlslPath.string(),
		_args,
		_profile.c_str(),
		_entryPoint.c_str()
	);
	if (!_compiledBlob)
	{
		ENGINE_ERRLOG(false, "シェーダーのコンパイルに失敗しました : %s",a_path.c_str());
		return nullptr;
	}

	SaveCso(_csoPath, _compiledBlob.Get());

	return CopyToD3DBlob(_compiledBlob.Get());
}

namespace Engine::Resource::Import
{
	D3D12_SHADER_BYTECODE CreateShaderByteCode(ID3DBlob* a_pBlob)
	{
		return CD3DX12_SHADER_BYTECODE(a_pBlob);
	}

}
