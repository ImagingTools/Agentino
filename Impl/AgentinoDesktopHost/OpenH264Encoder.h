#pragma once

#include "ImageConvert.h"
#include "Platform.h"
#include "SharedLibrary.h"

#include <memory>
#include <string>
#include <vector>

class ISVCEncoder;

namespace desktophost
{

/**
	Software H.264 encoder: Cisco's OpenH264, loaded at run time (the helper is not linked with
	it). Takes the image of any capture in memory, converts it to I420 and encodes it on the
	calling thread. Constrained Baseline, screen content mode, no frame skipping.

	The library is \p libraryPath, or the first one found of the usual names next to the program
	(Windows, macOS) or in the system libraries (Linux).
*/
class OpenH264Encoder: public IVideoEncoder
{
public:
	explicit OpenH264Encoder(std::string libraryPath);
	~OpenH264Encoder() override;

	// reimplemented (IVideoEncoder)
	bool Init(IScreenCapture& capture, const Config& config, FrameHandler handler, std::string& error) override;
	void Shutdown() override;
	bool Encode(IScreenCapture& capture, int64_t captureTicks, bool keyFrame) override;
	void SetBitrate(uint32_t bitrate) override;
	std::string Name() const override;
	bool IsHardware() const override { return false; }

	/// Library names tried when no path is given, in this order.
	static std::vector<std::string> DefaultLibraryPaths();

private:
	bool LoadEncoderLibrary(std::string& error);

	struct Output; // SFrameBSInfo, a typedef of an unnamed struct

	using CreateFunction = int (*)(ISVCEncoder**);
	using DestroyFunction = void (*)(ISVCEncoder*);

	const std::string m_libraryPath;
	SharedLibrary m_library;
	CreateFunction m_create = nullptr;
	DestroyFunction m_destroy = nullptr;
	std::string m_version;

	ISVCEncoder* m_encoder = nullptr;
	Config m_config;
	FrameHandler m_handler;
	I420Image m_image;
	std::vector<uint8_t> m_scaled;
	std::unique_ptr<Output> m_output;
	bool m_encodeErrorLogged = false;
};

} // namespace desktophost
