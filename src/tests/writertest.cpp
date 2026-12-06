// writertest.cpp: Synthetic aspect-fit test without desktop capture. Created 2026-12-02.
#include <iostream>
#include <cmath>
#include <stdexcept>
#include "encoding/videowriter.h"

int wmain(int argc, wchar_t **argv)
{
	try
	{
		if (argc != 2 && argc != 3) { throw std::runtime_error("Expected output path"); }
		rec::RECConfig config;
		config.m_width = 320;
		if (argc == 3) { config.m_audio = "system"; }
		config.m_height = 240;
		rec::RECVideoWriter writer;
		writer.open(config, std::filesystem::path(argv[1]));
		bool rejected = false;
		try { writer.write(rec::RECFrame{}, 0); }
		catch (const std::runtime_error &) { rejected = true; }
		if (!rejected) { throw std::runtime_error("Invalid frame was accepted"); }
		rec::RECFrame frame;
		frame.m_width = 320;
		frame.m_height = 160;
		frame.m_pixels.resize(320 * 160 * 4);
		for (std::size_t pixel = 0; pixel < frame.m_pixels.size(); pixel += 4)
		{
			frame.m_pixels[pixel + 2] = 255;
			frame.m_pixels[pixel + 3] = 255;
		}
		for (int index = 0; index < 30; ++index) { writer.write(frame, index); }
		if (argc == 3)
		{
			std::vector<float> samples(96000);
			for (int sample = 0; sample < 48000; ++sample)
			{
				samples[sample * 2] = samples[sample * 2 + 1] = static_cast<float>(0.2 * std::sin(sample * 6.283185307179586 * 440 / 48000));
			}
			writer.writeAudio(samples);
		}
		writer.finish();
		return 0;
	}
	catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
}
