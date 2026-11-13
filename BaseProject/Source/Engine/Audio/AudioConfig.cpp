#include "AudioConfig.h"

#include "Engine/EditorField/EditorField.h"

float Engine::Audio::AudioConfig::CalcOutputGainScale() const
{
	const float _db = std::clamp(outputGainDb, OUTPUT_GAIN_DB_MIN, OUTPUT_GAIN_DB_MAX);
	return std::pow(10.0f, _db / 20.0f);
}

void Engine::Audio::AudioConfig::DrawEdit(const Engine::EngineServices& /*a_services*/)
{
	Engine::EditorField::Field("Output Gain (dB)", outputGainDb, 0.1f, OUTPUT_GAIN_DB_MIN, OUTPUT_GAIN_DB_MAX);
	Engine::EditorField::Tooltip("出力全体に掛ける音量。音同士のつり合いはシーンの Sound 欄で決める。変えるとすぐ反映される");

	Engine::EditorField::Field("Mastering Limiter", isMasteringLimiter);
	Engine::EditorField::Tooltip("大きな音が重なったときの割れを防ぐ。反映は次の起動から");
}

void Engine::Audio::AudioConfig::Archive(Persistence::Archive& a_archive)
{
	a_archive.Field("outputGainDb", outputGainDb);
	a_archive.Field("isMasteringLimiter", isMasteringLimiter);
}
