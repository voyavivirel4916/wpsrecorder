// types.h: Owned frame data and recording contracts. Created 2026-12-02.
#ifndef REC_TYPES_H
#define REC_TYPES_H
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace rec
{
struct RECFrame
{
	int m_width = 0;
	int m_height = 0;
	std::uint64_t m_sequence = 0;
	std::vector<std::uint8_t> m_pixels;
};

struct RECConfig
{
	std::filesystem::path m_output;
	std::filesystem::path m_overlayState;
	std::string m_audio = "none";
	std::uint64_t m_windowHandle = 0;
	int m_regionX = 0;
	int m_regionY = 0;
	int m_regionWidth = 0;
	int m_regionHeight = 0;
	int m_width = 1920;
	int m_height = 1080;
	int m_fps = 30;
	int m_durationSeconds = 5;
	int m_bitrateKbps = 6000;
};

struct RECReport
{
	std::uint64_t m_framesWritten = 0;
	std::uint64_t m_framesCaptured = 0;
	std::uint64_t m_framesReused = 0;
	std::uint64_t m_framesOverwritten = 0;
	double m_recordSeconds = 0;
	double m_totalSeconds = 0;
	double m_captureMs = 0;
	double m_encodeMs = 0;
	double m_peakMemoryMb = 0;
	double m_audioPeak = 0;
	std::uint64_t m_audioSamples = 0;
	std::string m_encoder;
	std::string m_stopReason;
};
}
#endif
