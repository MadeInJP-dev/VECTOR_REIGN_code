#pragma once

namespace App::System::Camera
{
	/// <summary>
	/// フレームレートに依存しない指数減衰の補間係数
	/// </summary>
	/// <param name="a_rate">1秒あたりの減衰レート。0 以下なら追従しない</param>
	/// <param name="a_dt">経過時間(秒)</param>
	/// <returns>0..1 の補間係数</returns>
	inline float DampFactor(float a_rate, float a_dt)
	{
		if (!(a_rate > 0.0f) || !(a_dt > 0.0f)) return 0.0f;
		return 1.0f - std::exp(-a_rate * a_dt);
	}
}
