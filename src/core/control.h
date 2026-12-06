// control.h: Shared session commands and observable state. Created 2026-12-02.
#ifndef REC_CONTROL_H
#define REC_CONTROL_H
#include <atomic>
#include <cstdint>
namespace rec
{
struct RECControl
{
	std::atomic<bool> m_stop{false};
	std::atomic<bool> m_pauseRequested{false};
	std::atomic<bool> m_paused{false};
	std::atomic<bool> m_ready{false};
	std::atomic<std::uint64_t> m_frames{0};
	std::atomic<double> m_activeSeconds{0};
	std::atomic<double> m_elapsedSeconds{0};
};
}
#endif
