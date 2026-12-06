// videowriter.h: Encoding and muxing owner. Created 2026-12-02.
#ifndef REC_VIDEO_WRITER_H
#define REC_VIDEO_WRITER_H
#include <memory>
#include "core/types.h"

namespace rec
{
class RECVideoWriter
{
public:
	RECVideoWriter();
	~RECVideoWriter();
	RECVideoWriter(const RECVideoWriter &) = delete;
	RECVideoWriter &operator=(const RECVideoWriter &) = delete;
	void open(const RECConfig &config, const std::filesystem::path &temporary);
	void write(const RECFrame &frame, std::int64_t pts);
	void writeAudio(const std::vector<float> &samples);
	void finish();
	std::string encoderName() const;
private:
	struct RECImpl;
	std::unique_ptr<RECImpl> m_impl;
};
}
#endif
