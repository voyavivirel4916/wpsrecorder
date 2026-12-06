// screencapture.h: Thread-affine Windows capture adapter. Created 2026-12-02.
#ifndef REC_SCREEN_CAPTURE_H
#define REC_SCREEN_CAPTURE_H
#include <memory>
#include "core/types.h"

namespace rec
{
class RECScreenCapture
{
public:
	RECScreenCapture();
	~RECScreenCapture();
	RECScreenCapture(const RECScreenCapture &) = delete;
	RECScreenCapture &operator=(const RECScreenCapture &) = delete;
	void open();
	void open(const RECConfig &config);
	std::shared_ptr<RECFrame> next();
	std::string endReason() const;
private:
	struct RECImpl;
	std::unique_ptr<RECImpl> m_impl;
};
}
#endif
