// videowriter.cpp: Aspect-fit YUV conversion, H.264 and MP4. Created 2026-12-02.
#include "videowriter.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libswscale/swscale.h>
}

namespace rec
{
namespace
{
void Check(int result, const char *operation)
{
	if (result < 0)
	{
		char message[AV_ERROR_MAX_STRING_SIZE]{};
		av_strerror(result, message, sizeof(message));
		throw std::runtime_error(std::string(operation) + ": " + message);
	}
}
}

struct RECVideoWriter::RECImpl
{
	AVCodecContext *m_audio = nullptr;
	AVFrame *m_audioFrame = nullptr;
	AVStream *m_audioStream = nullptr;
	std::vector<float> m_pending;
	std::int64_t m_audioPts = 0;
	AVFormatContext *m_format = nullptr;
	AVCodecContext *m_encoder = nullptr;
	AVFrame *m_frame = nullptr;
	AVPacket *m_packet = nullptr;
	AVStream *m_stream = nullptr; // Owned by m_format.
	SwsContext *m_scaler = nullptr;
	~RECImpl()
	{
		av_frame_free(&m_audioFrame);
		avcodec_free_context(&m_audio);
		sws_freeContext(m_scaler);
		av_frame_free(&m_frame);
		av_packet_free(&m_packet);
		avcodec_free_context(&m_encoder);
		if (m_format)
		{
			if (m_format->pb) { avio_closep(&m_format->pb); }
			avformat_free_context(m_format);
		}
	}
	void drainAudio(bool flushing)
	{
		while (true)
		{
			const int result = avcodec_receive_packet(m_audio, m_packet);
			if (result == AVERROR_EOF || (result == AVERROR(EAGAIN) && !flushing)) { return; }
			Check(result, "receive audio packet");
			av_packet_rescale_ts(m_packet, m_audio->time_base, m_audioStream->time_base);
			m_packet->stream_index = m_audioStream->index;
			Check(av_interleaved_write_frame(m_format, m_packet), "write audio packet");
			av_packet_unref(m_packet);
		}
	}
	void emitAudio(bool final)
	{
		const auto block = static_cast<std::size_t>(m_audio->frame_size);
		while (m_pending.size() >= block * 2 || (final && !m_pending.empty()))
		{
			const int count = static_cast<int>(std::min(block, m_pending.size() / 2));
			m_audioFrame->nb_samples = m_audio->frame_size;
			Check(av_frame_make_writable(m_audioFrame), "make audio writable");
			for (int channel = 0; channel < 2; ++channel)
			{
				// FFmpeg supplies aligned storage; FLTP defines each plane as native floats.
				auto *plane = reinterpret_cast<float *>(m_audioFrame->data[channel]);
				for (int sample = 0; sample < count; ++sample) { plane[sample] = m_pending[sample * 2 + channel]; }
			}
			m_audioFrame->nb_samples = count;
			m_audioFrame->pts = m_audioPts;
			Check(avcodec_send_frame(m_audio, m_audioFrame), "send audio");
			m_audioPts += count;
			drainAudio(false);
			m_pending.erase(m_pending.begin(), m_pending.begin() + count * 2);
		}
	}

	void drain(bool flushing)
	{
		while (true)
		{
			const int result = avcodec_receive_packet(m_encoder, m_packet);
			if (result == AVERROR_EOF || (result == AVERROR(EAGAIN) && !flushing)) { return; }
			Check(result, "receive packet");
			if (m_packet->duration == 0) { m_packet->duration = 1; }
			av_packet_rescale_ts(m_packet, m_encoder->time_base, m_stream->time_base);
			m_packet->stream_index = m_stream->index;
			Check(av_interleaved_write_frame(m_format, m_packet), "write packet");
			av_packet_unref(m_packet);
		}
	}
};

RECVideoWriter::RECVideoWriter() : m_impl(std::make_unique<RECImpl>()) {}
RECVideoWriter::~RECVideoWriter() = default;

void RECVideoWriter::open(const RECConfig &config, const std::filesystem::path &temporary)
{
	Check(avformat_alloc_output_context2(&m_impl->m_format, nullptr, "mp4", nullptr), "allocate muxer");
	const AVCodec *codec = avcodec_find_encoder_by_name("libopenh264");
	if (!codec) { throw std::runtime_error("This build requires the libopenh264 encoder"); }
	m_impl->m_encoder = avcodec_alloc_context3(codec);
	m_impl->m_frame = av_frame_alloc();
	m_impl->m_packet = av_packet_alloc();
	m_impl->m_stream = avformat_new_stream(m_impl->m_format, nullptr);
	if (!m_impl->m_encoder || !m_impl->m_frame || !m_impl->m_packet || !m_impl->m_stream)
	{
		throw std::runtime_error("FFmpeg allocation failed");
	}
	auto *encoder = m_impl->m_encoder;
	encoder->width = config.m_width;
	encoder->height = config.m_height;
	encoder->pix_fmt = AV_PIX_FMT_YUV420P;
	encoder->time_base = AVRational{1, config.m_fps};
	encoder->framerate = AVRational{config.m_fps, 1};
	encoder->bit_rate = static_cast<std::int64_t>(config.m_bitrateKbps) * 1000;
	encoder->gop_size = config.m_fps * 2;
	encoder->max_b_frames = 0;
	encoder->thread_count = 4;
	if (m_impl->m_format->oformat->flags & AVFMT_GLOBALHEADER) { encoder->flags |= AV_CODEC_FLAG_GLOBAL_HEADER; }
	Check(avcodec_open2(encoder, codec, nullptr), "open H.264 encoder");
	Check(avcodec_parameters_from_context(m_impl->m_stream->codecpar, encoder), "copy parameters");
	m_impl->m_stream->time_base = encoder->time_base;
	m_impl->m_stream->avg_frame_rate = encoder->framerate;
	m_impl->m_frame->format = encoder->pix_fmt;
	m_impl->m_frame->width = encoder->width;
	m_impl->m_frame->height = encoder->height;
	Check(av_frame_get_buffer(m_impl->m_frame, 32), "allocate YUV buffer");
	if (config.m_audio != "none")
	{
		const AVCodec *audioCodec = avcodec_find_encoder(AV_CODEC_ID_AAC);
		if (!audioCodec) { throw std::runtime_error("AAC encoder unavailable"); }
		m_impl->m_audio = avcodec_alloc_context3(audioCodec);
		m_impl->m_audioFrame = av_frame_alloc();
		m_impl->m_audioStream = avformat_new_stream(m_impl->m_format, nullptr);
		if (!m_impl->m_audio || !m_impl->m_audioFrame || !m_impl->m_audioStream) { throw std::bad_alloc(); }
		auto *audio = m_impl->m_audio;
		audio->sample_rate = 48000;
		audio->sample_fmt = AV_SAMPLE_FMT_FLTP;
		audio->time_base = AVRational{1, 48000};
		audio->bit_rate = 192000;
		av_channel_layout_default(&audio->ch_layout, 2);
		if (m_impl->m_format->oformat->flags & AVFMT_GLOBALHEADER) { audio->flags |= AV_CODEC_FLAG_GLOBAL_HEADER; }
		Check(avcodec_open2(audio, audioCodec, nullptr), "open AAC encoder");
		Check(avcodec_parameters_from_context(m_impl->m_audioStream->codecpar, audio), "copy audio parameters");
		m_impl->m_audioStream->time_base = audio->time_base;
		m_impl->m_audioFrame->format = audio->sample_fmt;
		m_impl->m_audioFrame->sample_rate = audio->sample_rate;
		m_impl->m_audioFrame->nb_samples = audio->frame_size;
		Check(av_channel_layout_copy(&m_impl->m_audioFrame->ch_layout, &audio->ch_layout), "copy audio layout");
		Check(av_frame_get_buffer(m_impl->m_audioFrame, 0), "allocate audio samples");
	}
	Check(avio_open(&m_impl->m_format->pb, temporary.u8string().c_str(), AVIO_FLAG_WRITE), "open output");
	Check(avformat_write_header(m_impl->m_format, nullptr), "write MP4 header");
}

void RECVideoWriter::write(const RECFrame &source, std::int64_t pts)
{
	if (source.m_width <= 0 || source.m_height <= 0 || source.m_width > 16384 || source.m_height > 16384
		|| source.m_pixels.size() < static_cast<std::size_t>(source.m_width) * source.m_height * 4)
	{
		throw std::runtime_error("Invalid BGRA frame buffer");
	}
	auto *frame = m_impl->m_frame;
	Check(av_frame_make_writable(frame), "make frame writable");
	const double scale = std::min(static_cast<double>(frame->width) / source.m_width,
		static_cast<double>(frame->height) / source.m_height);
	const int width = std::max(2, static_cast<int>(source.m_width * scale) / 2 * 2);
	const int height = std::max(2, static_cast<int>(source.m_height * scale) / 2 * 2);
	const int offsetX = (frame->width - width) / 4 * 2;
	const int offsetY = (frame->height - height) / 4 * 2;
	for (int plane = 0; plane < 3; ++plane)
	{
		const int rows = plane == 0 ? frame->height : frame->height / 2;
		for (int y = 0; y < rows; ++y)
		{
			std::memset(frame->data[plane] + y * frame->linesize[plane], plane == 0 ? 16 : 128,
				frame->linesize[plane]);
		}
	}
	m_impl->m_scaler = sws_getCachedContext(m_impl->m_scaler, source.m_width, source.m_height,
		AV_PIX_FMT_BGRA, width, height, AV_PIX_FMT_YUV420P, SWS_BILINEAR, nullptr, nullptr, nullptr);
	if (!m_impl->m_scaler) { throw std::runtime_error("Cannot create pixel converter"); }
	const std::uint8_t *pixels[] = {source.m_pixels.data(), nullptr, nullptr, nullptr};
	const int strides[] = {source.m_width * 4, 0, 0, 0};
	std::uint8_t *destination[] = {
		frame->data[0] + offsetY * frame->linesize[0] + offsetX,
		frame->data[1] + offsetY / 2 * frame->linesize[1] + offsetX / 2,
		frame->data[2] + offsetY / 2 * frame->linesize[2] + offsetX / 2, nullptr};
	if (sws_scale(m_impl->m_scaler, pixels, strides, 0, source.m_height, destination, frame->linesize) != height)
	{
		throw std::runtime_error("Incomplete pixel conversion");
	}
	frame->pts = pts;
	const int result = avcodec_send_frame(m_impl->m_encoder, frame);
	if (result == AVERROR(EAGAIN))
	{
		m_impl->drain(false);
		Check(avcodec_send_frame(m_impl->m_encoder, frame), "resend frame");
	}
	else { Check(result, "send frame"); }
	m_impl->drain(false);
}

void RECVideoWriter::writeAudio(const std::vector<float> &samples)
{
	if (!m_impl->m_audio || samples.size() % 2 || samples.size() > 192000)
	{
		throw std::runtime_error("Invalid audio input");
	}
	m_impl->m_pending.insert(m_impl->m_pending.end(), samples.begin(), samples.end());
	m_impl->emitAudio(false);
}

void RECVideoWriter::finish()
{
	Check(avcodec_send_frame(m_impl->m_encoder, nullptr), "flush encoder");
	m_impl->drain(true);
	if (m_impl->m_audio)
	{
		m_impl->emitAudio(true);
		Check(avcodec_send_frame(m_impl->m_audio, nullptr), "flush audio");
		m_impl->drainAudio(true);
	}
	Check(av_write_trailer(m_impl->m_format), "write MP4 trailer");
	Check(avio_closep(&m_impl->m_format->pb), "close MP4");
}

std::string RECVideoWriter::encoderName() const { return m_impl->m_encoder->codec->name; }
}
