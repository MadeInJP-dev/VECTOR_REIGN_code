#pragma once
//==========================================================================================
// シェーダーの読み込み(.cso を読む・.hlsl をコンパイルする)。
// Shader は出来上がった中身を持つだけで、ファイルには触らない
//==========================================================================================
namespace Engine::Resource
{
	class ResourceManager;
	class Shader;

	namespace ShaderIO
	{
		/// <summary>
		/// シェーダーを読む(.hlsl ならコンパイルする)
		/// </summary>
		/// <param name="a_path">ファイルパス</param>
		/// <param name="a_setting">コンパイルの引数(空なら共通のインクルード先とデバッグ情報)</param>
		/// <param name="a_version">シェーダーモデル</param>
		/// <returns>読んだシェーダー</returns>
		Shader Read(const std::string& a_path, std::vector<LPCWSTR> a_setting = {}, const wchar_t* a_version = L"6_6");

		/// <summary>
		/// DXIL ライブラリ(レイトレ用)として読む
		/// </summary>
		/// <param name="a_path">ファイルパス</param>
		/// <param name="a_setting">コンパイルの引数(空なら共通のインクルード先とデバッグ情報)</param>
		/// <param name="a_version">シェーダーモデル</param>
		/// <returns>読んだシェーダー</returns>
		Shader ReadLibrary(const std::string& a_path, std::vector<LPCWSTR> a_setting = {}, const wchar_t* a_version = L"6_6");

		/// <summary>
		/// パスから読み込んでリソースマネージャーへ登録する(GUID はアセットデータベースから引く)
		/// </summary>
		/// <param name="a_resourceManager">登録先</param>
		/// <param name="a_path">ファイルパス</param>
		/// <returns>登録したハンドル(アセットデータベースに無ければ空)</returns>
		Handle<Shader> Load(ResourceManager& a_resourceManager, const std::string& a_path);
	}
}
