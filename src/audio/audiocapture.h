// audiocapture.h: Timestamp-aligned shared-mode WASAPI sources. Created 2026-12-02.
#ifndef REC_AUDIO_CAPTURE_H
#define REC_AUDIO_CAPTURE_H
#include <memory>
#include <string>
#include <vector>
#include <cstdint>
namespace rec
{
class RECAudioCapture
{
public:
	RECAudioCapture();
	~RECAudioCapture();
	RECAudioCapture(const RECAudioCapture &) = delete;
	RECAudioCapture &operator=(const RECAudioCapture &) = delete;
	void open(const std::string &mode);
	void start();
	std::vector<float> readUntil(std::int64_t sampleLimit);
private:
	struct RECImpl;
	std::unique_ptr<RECImpl> m_impl;
};
}
#endif
