#pragma once

namespace Engine::Resource
{
	enum class EShaderStage
	{
		Unknown,
		VS,
		PS,
		GS,
		HS,
		DS,
		CS,
		MS,
		AS,
		Lib,	// DXILライブラリ(レイトレ用)
	};

	//==========================================================================================
	//
	// シェーダー
	//
	// ラスタライザ用もレイトレ用(DXILライブラリ)も、このクラス1つで扱う。
	// どちらも DXC で同じ手順でコンパイルするため分ける理由がなく、
	// 統一することで .cso キャッシュとエラー出力がレイトレ側にも効く。
	//
	//==========================================================================================
	class Shader
	{
	public:
		Shader() = default;
		~Shader() = default;
		NON_COPYABLE_MOVABLE(Shader);

		/// <summary>
		/// 出来上がった中身(.cso を読んだもの・コンパイルしたもの)を預かる。読むのは ShaderIO
		/// </summary>
		/// <param name="a_path">元のファイルパス(ログ用)</param>
		/// <param name="a_cpBlob">中身</param>
		/// <param name="a_stage">シェーダーの段(分からなければ Unknown)</param>
		void SetCompiled(const std::string& a_path, const ComPtr<ID3DBlob>& a_cpBlob, EShaderStage a_stage);

		// 解放
		void Release();

		// バイトコード取得
		const D3D12_SHADER_BYTECODE& GetByteCode() const;

		ID3DBlob* Get() const;
		EShaderStage GetStage() const { return m_stage; }
	private:

		// パス
		std::string m_path = "";

		// シェーダーデータ
		ComPtr<ID3DBlob> m_cpBlob;
		D3D12_SHADER_BYTECODE m_byteCode;

		EShaderStage m_stage = EShaderStage::Unknown;
	};
}
