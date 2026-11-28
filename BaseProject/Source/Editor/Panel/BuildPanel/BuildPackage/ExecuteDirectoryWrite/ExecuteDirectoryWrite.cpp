#include "ExecuteDirectoryWrite.h"

#include "Editor/Panel/BuildPanel/BuildContext.h"
#include "Editor/Panel/BuildPanel/BuildSettings.h"
#include "Editor/Panel/BuildPanel/BuildPackage/BuildPlan/BuildPlan.h"
#include "Editor/Panel/BuildPanel/Converter/AssetConverterRegistry.h"

#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetMetaIO.h"

#include "Application/Game/GameManager/GameManager.h"

#include <charconv>
#include <chrono>
#include <map>
#include <optional>
#include <sstream>

// .assetmeta とエンジン設定を書き換えるので JSON の実体を触る
#pragma warning(push, 0)
#include <nlohmannJSON/json.hpp>
#pragma warning(pop)

namespace Editor::Build
{
	namespace
	{
		// エンジン設定のファイル名と、起動設定のグループ名(MainEngine が ConfigRegistry へ登録する名前)
		constexpr const char* ENGINE_DATA_FILE_NAME = "EngineData.ojoptn";
		constexpr const char* BUILD_CONFIG_GROUP = "BuildConfig";

		// 保存は JSON とバイナリを続けて書くので、書いた順のぶんだけ JSON が新しく見えることがある
		constexpr auto SAVE_TOLERANCE = std::chrono::seconds(2);

		// 参照を拾うソースコード(exe が古くないかの目安)
		constexpr std::array<std::string_view, 3> SOURCE_CODE_EXTENSIONS = { ".h", ".cpp", ".inl" };

		bool StartsWith(std::string_view a_str, std::string_view a_prefix)
		{
			return a_str.size() >= a_prefix.size() && a_str.compare(0, a_prefix.size(), a_prefix) == 0;
		}

		std::string ToLower(std::string a_str)
		{
			std::transform(a_str.begin(), a_str.end(), a_str.begin(),
				[](unsigned char a_c) { return static_cast<char>(std::tolower(a_c)); });
			return a_str;
		}

		bool ContainsIgnoreCase(const std::vector<std::string>& a_vec, const std::string& a_value)
		{
			const std::string _value = ToLower(a_value);
			for (const auto& _item : a_vec)
			{
				if (ToLower(_item) == _value) return true;
			}
			return false;
		}

		// 注意の文に出すアセットの名前
		std::string ToLabel(const Engine::Resource::AssetProperty& a_prop)
		{
			return std::string("[") + Engine::Resource::GetAssetTypeName(a_prop.type) + "] " + Core::File::ToUTF8(std::filesystem::path(a_prop.filePath));
		}

		// バイナリと対になる JSON の方が新しいか : バイナリへ反映されていない
		bool IsJsonNewerThanBinary(const std::filesystem::path& a_binaryPath)
		{
			std::filesystem::path _jsonPath = a_binaryPath;
			_jsonPath.replace_extension(".oj" + ToLower(a_binaryPath.extension().string()).substr(3));

			std::error_code _ec;
			std::error_code _jsonEc;
			const auto _binaryTime = std::filesystem::last_write_time(a_binaryPath, _ec);
			const auto _jsonTime = std::filesystem::last_write_time(_jsonPath, _jsonEc);
			return !_ec && !_jsonEc && _jsonTime > _binaryTime + SAVE_TOLERANCE;
		}

		// ディレクトリ以下のソースコードで一番新しい更新時刻
		std::filesystem::file_time_type GetNewestSourceTime(const std::filesystem::path& a_dir)
		{
			auto _newest = std::filesystem::file_time_type::min();

			std::error_code _ec;
			for (const auto& _entry : std::filesystem::recursive_directory_iterator(
				a_dir, std::filesystem::directory_options::skip_permission_denied, _ec))
			{
				if (!_entry.is_regular_file(_ec)) continue;

				const std::string _ext = ToLower(_entry.path().extension().string());
				if (std::find(SOURCE_CODE_EXTENSIONS.begin(), SOURCE_CODE_EXTENSIONS.end(), _ext) == SOURCE_CODE_EXTENSIONS.end()) continue;

				const auto _time = _entry.last_write_time(_ec);
				if (!_ec && _time > _newest) _newest = _time;
			}
			return _newest;
		}

		//==================================================================================
		// Visual Studio の場所
		//
		// VS 2017 以降はレジストリに載らないので、VS に付いてくる vswhere.exe に聞く。
		// C++ のツールが入っているもののうち一番新しいもの。見つからなければ空
		//==================================================================================
		std::filesystem::path FindVisualStudioPath()
		{
			std::array<wchar_t, MAX_PATH> _programFiles = {};
			const DWORD _length = GetEnvironmentVariableW(L"ProgramFiles(x86)", _programFiles.data(), static_cast<DWORD>(_programFiles.size()));
			if (_length == 0 || _length >= _programFiles.size()) return {};

			const std::filesystem::path _vswhere = std::filesystem::path(_programFiles.data()) / L"Microsoft Visual Studio" / L"Installer" / L"vswhere.exe";
			std::error_code _ec;
			if (!std::filesystem::is_regular_file(_vswhere, _ec)) return {};

			// 出力を受け取るパイプ(読む側は子へ渡さない)
			SECURITY_ATTRIBUTES _security = {};
			_security.nLength = static_cast<DWORD>(sizeof(_security));
			_security.bInheritHandle = TRUE;
			HANDLE _readPipe = nullptr;
			HANDLE _writePipe = nullptr;
			if (!CreatePipe(&_readPipe, &_writePipe, &_security, 0)) return {};
			SetHandleInformation(_readPipe, HANDLE_FLAG_INHERIT, 0);

			STARTUPINFOW _startup = {};
			_startup.cb = static_cast<DWORD>(sizeof(_startup));
			_startup.dwFlags = STARTF_USESTDHANDLES;
			_startup.hStdOutput = _writePipe;
			_startup.hStdError = _writePipe;

			std::wstring _command = L"\"" + _vswhere.wstring()
				+ L"\" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath -utf8";

			PROCESS_INFORMATION _process = {};
			const BOOL _isStarted = CreateProcessW(
				nullptr, _command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &_startup, &_process);

			// 子が書き終えたら読み切れるよう、こちらの書く側は先に閉じる
			CloseHandle(_writePipe);

			std::string _output = {};
			if (_isStarted)
			{
				std::array<char, 512> _buffer = {};
				DWORD _readSize = 0;
				while (ReadFile(_readPipe, _buffer.data(), static_cast<DWORD>(_buffer.size()), &_readSize, nullptr) && _readSize > 0)
				{
					_output.append(_buffer.data(), _readSize);
				}
				WaitForSingleObject(_process.hProcess, 5000);
				CloseHandle(_process.hProcess);
				CloseHandle(_process.hThread);
			}
			CloseHandle(_readPipe);

			// 1行目だけ(末尾の改行を落とす)
			const size_t _lineEnd = _output.find_first_of("\r\n");
			if (_lineEnd != std::string::npos) _output.resize(_lineEnd);
			if (_output.empty()) return {};

			return Core::File::FromUTF8(_output);
		}

		// "14.52.37025" のような版を比べられる形にする(数字でないところは 0)
		std::vector<int> ParseVersion(const std::string& a_text)
		{
			std::vector<int> _versionVec = {};
			std::stringstream _stream(a_text);
			std::string _part = {};
			while (std::getline(_stream, _part, '.'))
			{
				int _value = 0;
				std::from_chars(_part.data(), _part.data() + _part.size(), _value);
				_versionVec.push_back(_value);
			}
			return _versionVec;
		}

		//==================================================================================
		// x64 の再頒布ファイルの置き場(<VS>/VC/Redist/MSVC/<版>/x64)
		//
		// 版は VS が既定として書いているもの。読めなければ置いてある中で一番新しいもの。
		// 配る dll はビルドに使ったものと同じか新しくないといけないので、古い版は選ばない
		//==================================================================================
		std::filesystem::path FindVCRedistDirectory()
		{
			const std::filesystem::path _vsPath = FindVisualStudioPath();
			if (_vsPath.empty()) return {};

			const std::filesystem::path _msvcDir = _vsPath / "VC" / "Redist" / "MSVC";
			std::error_code _ec;

			std::string _defaultVersion = {};
			{
				std::ifstream _ifs(_vsPath / "VC" / "Auxiliary" / "Build" / "Microsoft.VCRedistVersion.default.txt");
				if (_ifs.is_open()) _ifs >> _defaultVersion;
			}
			if (!_defaultVersion.empty() && std::filesystem::is_directory(_msvcDir / _defaultVersion / "x64", _ec))
			{
				return _msvcDir / _defaultVersion / "x64";
			}

			std::filesystem::path _newestDir = {};
			std::vector<int> _newestVersion = {};
			for (const auto& _entry : std::filesystem::directory_iterator(_msvcDir, _ec))
			{
				const std::string _name = _entry.path().filename().string();
				if (_name.empty() || !std::isdigit(static_cast<unsigned char>(_name.front()))) continue;
				if (!std::filesystem::is_directory(_entry.path() / "x64", _ec)) continue;

				const std::vector<int> _version = ParseVersion(_name);
				if (_newestDir.empty() || _version > _newestVersion)
				{
					_newestDir = _entry.path() / "x64";
					_newestVersion = _version;
				}
			}
			return _newestDir;
		}

		// ファイルの中身の a_offset から T を読む。はみ出すなら false
		template <class T>
		bool ReadAt(const std::vector<char>& a_image, size_t a_offset, T& a_out)
		{
			if (a_offset > a_image.size() || a_image.size() - a_offset < sizeof(T)) return false;
			std::memcpy(&a_out, a_image.data() + a_offset, sizeof(T));
			return true;
		}

		//==================================================================================
		// x64 の exe / dll が読む dll の名前(小文字)
		//
		// PE の import テーブルと遅延読み込みのテーブルを読む。
		// LoadLibrary で読むもの(dxcompiler が読む dxil など)はここに出てこない。
		// 読めない・x64 でないときは std::nullopt
		//==================================================================================
		std::optional<std::vector<std::string>> ReadImportedDllNames(const std::filesystem::path& a_path)
		{
			std::ifstream _ifs(a_path, std::ios::binary);
			if (!_ifs.is_open()) return std::nullopt;
			const std::vector<char> _image((std::istreambuf_iterator<char>(_ifs)), std::istreambuf_iterator<char>());

			IMAGE_DOS_HEADER _dos = {};
			if (!ReadAt(_image, 0, _dos) || _dos.e_magic != IMAGE_DOS_SIGNATURE || _dos.e_lfanew < 0) return std::nullopt;

			const size_t _ntOffset = static_cast<size_t>(_dos.e_lfanew);
			IMAGE_NT_HEADERS64 _nt = {};
			if (!ReadAt(_image, _ntOffset, _nt)
				|| _nt.Signature != IMAGE_NT_SIGNATURE
				|| _nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
			{
				return std::nullopt;
			}

			// 区画の表 : RVA をファイルの位置に直すのに使う
			std::vector<IMAGE_SECTION_HEADER> _sectionVec(_nt.FileHeader.NumberOfSections);
			const size_t _sectionOffset = _ntOffset + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + _nt.FileHeader.SizeOfOptionalHeader;
			for (size_t i = 0; i < _sectionVec.size(); ++i)
			{
				if (!ReadAt(_image, _sectionOffset + i * sizeof(IMAGE_SECTION_HEADER), _sectionVec[i])) return std::nullopt;
			}

			// どの区画にも入らない RVA は 0(ヘッダーの中を指すことは無い)
			const auto _toFileOffset = [&_sectionVec](DWORD a_rva) -> size_t
			{
				for (const auto& _section : _sectionVec)
				{
					const DWORD _size = (std::max)(_section.Misc.VirtualSize, _section.SizeOfRawData);
					if (a_rva >= _section.VirtualAddress && a_rva - _section.VirtualAddress < _size)
					{
						return static_cast<size_t>(a_rva - _section.VirtualAddress) + _section.PointerToRawData;
					}
				}
				return 0;
			};

			const auto _readName = [&_image, &_toFileOffset](DWORD a_rva) -> std::string
			{
				const size_t _offset = _toFileOffset(a_rva);
				if (_offset == 0 || _offset >= _image.size()) return {};

				const auto _begin = _image.begin() + static_cast<std::ptrdiff_t>(_offset);
				return ToLower(std::string(_begin, std::find(_begin, _image.end(), '\0')));
			};

			std::vector<std::string> _nameVec = {};
			const auto& _directories = _nt.OptionalHeader.DataDirectory;

			// 起動時に読むもの
			if (const DWORD _rva = _directories[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress; _rva != 0)
			{
				size_t _offset = _toFileOffset(_rva);
				IMAGE_IMPORT_DESCRIPTOR _desc = {};
				while (_offset != 0 && ReadAt(_image, _offset, _desc) && _desc.Name != 0)
				{
					_nameVec.push_back(_readName(_desc.Name));
					_offset += sizeof(IMAGE_IMPORT_DESCRIPTOR);
				}
			}

			// 初めて呼んだときに読むもの(/DELAYLOAD)
			if (const DWORD _rva = _directories[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT].VirtualAddress; _rva != 0)
			{
				size_t _offset = _toFileOffset(_rva);
				IMAGE_DELAYLOAD_DESCRIPTOR _desc = {};
				while (_offset != 0 && ReadAt(_image, _offset, _desc) && _desc.DllNameRVA != 0)
				{
					_nameVec.push_back(_readName(_desc.DllNameRVA));
					_offset += sizeof(IMAGE_DELAYLOAD_DESCRIPTOR);
				}
			}

			std::erase_if(_nameVec, [](const std::string& a_name) { return a_name.empty(); });
			return _nameVec;
		}
	}

	bool ExecuteDirectoryWrite::Build(const BuildContext& a_context, BuildPlan& a_plan)
	{
		m_placedAssetSet.clear();

		const bool _isSuccess = CopyExe(a_context, a_plan);
		CopyAsset(a_context, a_plan);
		CopyData(a_context, a_plan);
		CheckStartupScenes(a_plan);
		return _isSuccess;
	}

	bool ExecuteDirectoryWrite::CopyExe(const BuildContext& a_context, BuildPlan& a_plan)
	{
		const BuildSettings& _settings = *a_context.pSettings;

		// ビルド済みのものをコピーするのみなので実行済みエグゼを探す
		std::error_code _ec;
		if (!std::filesystem::is_regular_file(a_context.srcExePath, _ec))
		{
			a_plan.AddError("実行ファイルが見つかりません(Release でビルドしてください) : " + Core::File::ToUTF8(a_context.srcExePath));
			return false;
		}

		// 置くときの名前 : 拡張子を書き忘れても exe にする
		std::filesystem::path _exeName = _settings.exeName.empty()
			? a_context.srcExePath.filename()
			: Core::File::FromUTF8(_settings.exeName);
		if (!_exeName.has_extension()) _exeName += ".exe";

		a_plan.AddCopyFile(a_context.srcExePath, a_context.executeDirectory / _exeName);

		// ソースより古い exe は、最後の変更が入っていない
		const auto _exeTime = std::filesystem::last_write_time(a_context.srcExePath, _ec);
		if (!_ec && GetNewestSourceTime(a_context.srcSourceDirectory) > _exeTime)
		{
			a_plan.AddWarning("実行ファイルがソースより古いです。ビルドし直してから書き出してください : " + Core::File::ToUTF8(a_context.srcExePath));
		}

		// exe と同じフォルダの dll(assimp・dxcompiler など)
		if (_settings.isCopyDll)
		{
			for (const auto& _entry : std::filesystem::directory_iterator(a_context.srcExePath.parent_path(), _ec))
			{
				if (!_entry.is_regular_file(_ec)) continue;
				if (ToLower(_entry.path().extension().string()) != ".dll") continue;

				a_plan.AddCopyFile(_entry.path(), a_context.executeDirectory / _entry.path().filename());
			}
		}

		if (_settings.isCopyRuntimeDll)
		{
			CopyRuntimeDll(a_context, a_plan);
		}

		// 一緒に置くもの(説明書など) : フォルダならフォルダごと
		for (const auto& _extra : _settings.extraFileVec)
		{
			const std::filesystem::path _path = Core::File::FromUTF8(_extra);
			const std::filesystem::path _dst = a_context.executeDirectory / _path.filename();

			if (a_plan.AddCopyFile(_path, _dst)) continue;
			if (a_plan.AddCopyDirectory(_path, _dst)) continue;

			a_plan.AddWarning("一緒に置くファイルが見つかりません : " + _extra);
		}

		return true;
	}

	void ExecuteDirectoryWrite::CopyRuntimeDll(const BuildContext& a_context, BuildPlan& a_plan)
	{
		constexpr const char* NOT_FOUND_MESSAGE =
			"C++ ランタイムの dll(Visual Studio の Redist)が見つからないので置きません。"
			"配る先に VC++ 再頒布パッケージが入っていないと起動できません";

		const std::filesystem::path _redistDir = FindVCRedistDirectory();
		if (_redistDir.empty())
		{
			a_plan.AddWarning(NOT_FOUND_MESSAGE);
			return;
		}

		//------------------------------------------------------------------
		// 置ける dll : CRT(vcruntime140 / msvcp140 など)と OpenMP(vcomp140)。
		// フォルダ名は VS の版で変わる(Microsoft.VC145.CRT など)ので末尾で見る
		//------------------------------------------------------------------
		std::map<std::string, std::filesystem::path> _redistDllMap = {};
		std::error_code _ec;
		for (const auto& _dirEntry : std::filesystem::directory_iterator(_redistDir, _ec))
		{
			if (!_dirEntry.is_directory(_ec)) continue;

			const std::string _dirName = ToLower(_dirEntry.path().filename().string());
			if (!_dirName.ends_with(".crt") && !_dirName.ends_with(".openmp")) continue;

			for (const auto& _fileEntry : std::filesystem::directory_iterator(_dirEntry.path(), _ec))
			{
				if (!_fileEntry.is_regular_file(_ec)) continue;
				if (ToLower(_fileEntry.path().extension().string()) != ".dll") continue;

				_redistDllMap.emplace(ToLower(_fileEntry.path().filename().string()), _fileEntry.path());
			}
		}

		if (_redistDllMap.empty())
		{
			a_plan.AddWarning(std::string(NOT_FOUND_MESSAGE) + " : " + Core::File::ToUTF8(_redistDir));
			return;
		}

		// exe の横の dll を先に積んでいるので、同じ名前があればそちらが残る
		const auto _addCopy = [&](const std::filesystem::path& a_src)
		{
			a_plan.AddCopyFile(a_src, a_context.executeDirectory / a_src.filename());
		};

		// exe が読む dll が分からなければ、置ける dll を全部置く(足りないよりはよい)
		const std::optional<std::vector<std::string>> _exeImportVec = ReadImportedDllNames(a_context.srcExePath);
		if (!_exeImportVec)
		{
			a_plan.AddWarning("実行ファイルが読む dll を調べられないので、C++ ランタイムの dll を全部置きます : " + Core::File::ToUTF8(a_context.srcExePath));
			for (const auto& [_name, _path] : _redistDllMap) _addCopy(_path);
			return;
		}

		//------------------------------------------------------------------
		// exe が読むものだけ置く。置いた dll が読む Redist の dll もたどる
		// (msvcp140 が vcruntime140 を読む、など)
		//------------------------------------------------------------------
		std::vector<std::string> _pendingVec = *_exeImportVec;
		std::unordered_set<std::string> _placedSet = {};
		while (!_pendingVec.empty())
		{
			const std::string _name = std::move(_pendingVec.back());
			_pendingVec.pop_back();

			const auto _it = _redistDllMap.find(_name);
			if (_it == _redistDllMap.end() || !_placedSet.insert(_name).second) continue;

			_addCopy(_it->second);

			if (auto _importVec = ReadImportedDllNames(_it->second))
			{
				_pendingVec.insert(_pendingVec.end(), _importVec->begin(), _importVec->end());
			}
		}
	}

	void ExecuteDirectoryWrite::CheckStartupScenes(BuildPlan& a_plan) const
	{
		// 置くのはバイナリ(.obgmdt)なので、それを読む
		const auto _scenes = App::Game::GameManager::ReadStartupScenesFromBinary();

		if (!_scenes.first.IsValid())
		{
			a_plan.AddError("ゲーム設定(Asset/Data/Game/GameData)に初回シーンがありません。エディターで選んで保存してください");
		}
		else if (!m_placedAssetSet.contains(_scenes.first))
		{
			a_plan.AddError("初回シーン(" + _scenes.first.String() + ")が実行フォルダに入りません。シーンを保存し直すか、書き出しの対象に入れてください");
		}

		// ロード画面は無くても動く。指しているのに入らないときだけ止める
		if (_scenes.loading.IsValid() && !m_placedAssetSet.contains(_scenes.loading))
		{
			a_plan.AddError("ロード画面のシーン(" + _scenes.loading.String() + ")が実行フォルダに入りません。シーンを保存し直すか、書き出しの対象に入れてください");
		}
	}

	void ExecuteDirectoryWrite::CopyAsset(const BuildContext& a_context, BuildPlan& a_plan)
	{
		if (!a_context.pAssetDatabase) return;

		for (const auto& _guid : a_context.assetGUIDVec)
		{
			const auto* _pProp = a_context.pAssetDatabase->GetAssetProperty(_guid);
			if (!_pProp) continue;

			const auto* _pConverter = AssetConverterRegistry::Find(_pProp->type);
			if (!_pConverter)
			{
				a_plan.AddWarning(ToLabel(*_pProp) + " : 書き出し方の決まっていない種別なので入れません");
				continue;
			}

			const std::vector<std::string> _extVec = SelectRuntimeExtensions(a_context, *_pProp, *_pConverter);
			if (_extVec.empty())
			{
				a_plan.AddWarning(ToLabel(*_pProp) + " : 実行用のファイル(" + _pConverter->GetOutputExtension() + ")が無いので入れません。コンバートしてください");
				continue;
			}
			m_placedAssetSet.insert(_guid);

			if (_pConverter->IsOutdated(*_pProp))
			{
				a_plan.AddWarning(ToLabel(*_pProp) + " : JSON の方が新しいです(バイナリが古い)。開いて保存し直してください");
			}

			for (const auto& _ext : _extVec)
			{
				const std::filesystem::path _path = _pProp->filePath + _ext;
				a_plan.AddCopyFile(_path, a_context.executeDirectory / _path);
			}

			// 横に置く別のファイル : 無くても既定値で動くが、JSON だけあるなら保存し直しが要る。
			// アセットデータベースの一覧には載らないものなので .assetmeta へは書かない
			for (const auto& _ext : _pConverter->GetCompanionExtensions())
			{
				const std::filesystem::path _path = _pProp->filePath + _ext;
				if (a_plan.AddCopyFile(_path, a_context.executeDirectory / _path))
				{
					if (IsJsonNewerThanBinary(_path))
					{
						a_plan.AddWarning(ToLabel(*_pProp) + " : " + _ext + " より JSON の方が新しいです(バイナリが古い)。保存し直してください");
					}
					continue;
				}

				std::error_code _ec;
				if (std::filesystem::is_regular_file(_pProp->filePath + ".oj" + _ext.substr(3), _ec))
				{
					a_plan.AddWarning(ToLabel(*_pProp) + " : " + _ext + " が無いので入れません。保存し直してください");
				}
			}

			WriteMetaFile(a_context, *_pProp, _extVec, a_plan);
		}
	}

	void ExecuteDirectoryWrite::CopyData(const BuildContext& a_context, BuildPlan& a_plan)
	{
		const BuildSettings& _settings = *a_context.pSettings;

		for (const auto& _dir : _settings.dataDirectoryVec)
		{
			const std::filesystem::path _dirPath = Core::File::FromUTF8(_dir);

			// 置き場は作業ディレクトリからの相対位置をそのまま使うので、絶対パスは受けない
			if (_dirPath.is_absolute())
			{
				a_plan.AddWarning("Data のフォルダは作業ディレクトリからの相対パスで書いてください : " + _dir);
				continue;
			}

			std::error_code _ec;
			if (!std::filesystem::is_directory(_dirPath, _ec))
			{
				a_plan.AddWarning("Data のフォルダが見つかりません : " + _dir);
				continue;
			}

			for (const auto& _entry : std::filesystem::recursive_directory_iterator(
				_dirPath, std::filesystem::directory_options::skip_permission_denied, _ec))
			{
				if (!_entry.is_regular_file(_ec)) continue;

				const std::filesystem::path& _path = _entry.path();
				const std::string _ext = ToLower(_path.extension().string());
				const bool _isBinary = StartsWith(_ext, ".ob");
				if (!_isBinary && !ContainsIgnoreCase(_settings.jsonKeepExtensionVec, _ext)) continue;

				// エンジン設定は起動設定を書き換えて置く
				if (_settings.isOverrideBuildConfig && _path.filename() == ENGINE_DATA_FILE_NAME)
				{
					WriteEngineData(a_context, _path, a_plan);
					continue;
				}

				a_plan.AddCopyFile(_path, a_context.executeDirectory / _path);

				// 対になる JSON の方が新しければ、バイナリへ反映されていない
				if (_isBinary && IsJsonNewerThanBinary(_path))
				{
					a_plan.AddWarning("JSON の方が新しいです(バイナリが古い)。保存し直してください : " + Core::File::ToUTF8(_path));
				}
			}
		}
	}

	std::vector<std::string> ExecuteDirectoryWrite::SelectRuntimeExtensions(
		const BuildContext& a_context,
		const Engine::Resource::AssetProperty& a_prop,
		const IAssetConverter& a_converter
	) const
	{
		std::error_code _ec;

		// 変換するもの : 変換後のファイルだけ
		const std::string _outExt = a_converter.GetOutputExtension();
		if (!_outExt.empty())
		{
			if (std::filesystem::is_regular_file(a_prop.filePath + _outExt, _ec)) return { _outExt };
			return {};
		}

		// そのまま読むもの : 置いてあるもののうち、開発用の JSON 以外(JSON 固定で読むものは置く)
		std::vector<std::string> _extVec = {};
		for (const auto& _ext : a_prop.extensionsVec)
		{
			if (!std::filesystem::is_regular_file(a_prop.filePath + _ext, _ec)) continue;
			if (StartsWith(ToLower(_ext), ".oj") && !ContainsIgnoreCase(a_context.pSettings->jsonKeepExtensionVec, _ext)) continue;

			_extVec.push_back(_ext);
		}
		return _extVec;
	}

	void ExecuteDirectoryWrite::WriteMetaFile(
		const BuildContext& a_context,
		const Engine::Resource::AssetProperty& a_prop,
		const std::vector<std::string>& a_extensionVec,
		BuildPlan& a_plan
	)
	{
		namespace AssetMetaIO = Engine::Resource::AssetMetaIO;

		// 元のメタファイルを土台にする(GUID・種別・依存・インポート設定はそのまま引き継ぐ)
		const std::filesystem::path _srcMetaPath = AssetMetaIO::MakeMetaPath(a_prop.filePath, a_prop.sourceExtension);
		Engine::Resource::AssetMeta _meta = AssetMetaIO::Read(_srcMetaPath).value_or(Engine::Resource::AssetMeta{});
		_meta.version = Engine::Resource::ASSET_META_VERSION;
		_meta.guid = a_prop.guid;
		_meta.type = a_prop.type;

		//------------------------------------------------------------------
		// 置いたファイルだけを載せる : 実行時は起動時に実際のファイルから作り直されるが、食い違いを残さない。
		// 開発用の元ファイル(.gltf / .png など)は置かないので、元ファイルは置いたものから選び直し、
		// メタファイルの名前もそれに合わせる(Sand.gltf.assetmeta → Sand.obmdl.assetmeta)
		//------------------------------------------------------------------
		_meta.files = a_extensionVec;
		_meta.sourceExtension = AssetMetaIO::ChooseSourceExtension(a_prop.type, a_extensionVec);

		const std::filesystem::path _metaPath = AssetMetaIO::MakeMetaPath(a_prop.filePath, _meta.sourceExtension);
		a_plan.AddWriteText(a_context.executeDirectory / _metaPath, AssetMetaIO::ToText(_meta));
	}

	void ExecuteDirectoryWrite::WriteEngineData(const BuildContext& a_context, const std::filesystem::path& a_src, BuildPlan& a_plan)
	{
		const std::filesystem::path _dst = a_context.executeDirectory / a_src;

		nlohmann::json _json;
		{
			std::ifstream _ifs(a_src);
			try
			{
				if (_ifs.is_open()) _ifs >> _json;
			}
			catch (const nlohmann::json::parse_error&)
			{
				_json = nullptr;
			}
		}

		if (!_json.is_object())
		{
			a_plan.AddWarning("エンジン設定が読めないので、起動設定を書き換えずに置きます : " + Core::File::ToUTF8(a_src));
			a_plan.AddCopyFile(a_src, _dst);
			return;
		}

		// 項目とキーは起動設定の一覧(GetBuildConfigItems)から引く
		auto& _group = _json[BUILD_CONFIG_GROUP];
		for (const auto& _item : Engine::Config::GetBuildConfigItems())
		{
			_group[_item.key] = a_context.pSettings->executeBuildConfig.*_item.pValue;
		}
		a_plan.AddWriteText(_dst, _json.dump(4));
	}
}
