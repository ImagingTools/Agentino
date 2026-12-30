#include "OpenH264Encoder.h"

#include "Clock.h"
#include "Log.h"

#include <wels/codec_api.h>

#include <format>

namespace desktophost
{

namespace
{

using VersionFunction = OpenH264Version (*)();

constexpr int SupportedMajorVersion = 2;

} // namespace

struct OpenH264Encoder::Output
{
	SFrameBSInfo info;
};

OpenH264Encoder::OpenH264Encoder(std::string libraryPath)
	:m_libraryPath(std::move(libraryPath))
{
}

OpenH264Encoder::~OpenH264Encoder()
{
	Shutdown();
}

std::vector<std::string> OpenH264Encoder::DefaultLibraryPaths()
{
#if defined(_WIN32)
	const std::string directory = SharedLibrary::ProgramDirectory();
	return {directory + "openh264.dll", directory + "openh264-2.6.0-win64.dll"};
#elif defined(__APPLE__)
	const std::string directory = SharedLibrary::ProgramDirectory();
	return {directory + "libopenh264.dylib", directory + "libopenh264.8.dylib", directory + "libopenh264.7.dylib"};
#else
	// The library of the distribution, or the one next to the program.
	const std::string directory = SharedLibrary::ProgramDirectory();
	return {"libopenh264.so.8", "libopenh264.so.7", "libopenh264.so.6", directory + "libopenh264.so"};
#endif
}

bool OpenH264Encoder::LoadEncoderLibrary(std::string& error)
{
	if (m_library.IsLoaded()){
		return true;
	}

	const std::vector<std::string> paths = m_libraryPath.empty() ? DefaultLibraryPaths() : std::vector<std::string>{m_libraryPath};
	std::string errors;
	for (const std::string& path : paths){
		std::string loadError;
		if (!m_library.Load(path, loadError)){
			errors += (errors.empty() ? "" : "; ") + loadError;
			continue;
		}

		m_create = reinterpret_cast<CreateFunction>(m_library.Symbol("WelsCreateSVCEncoder"));
		m_destroy = reinterpret_cast<DestroyFunction>(m_library.Symbol("WelsDestroySVCEncoder"));
		const auto version = reinterpret_cast<VersionFunction>(m_library.Symbol("WelsGetCodecVersion"));
		if (m_create == nullptr || m_destroy == nullptr || version == nullptr){
			errors += (errors.empty() ? "" : "; ") + std::format("'{}' is not an OpenH264 library", path);
			m_library.Unload();
			continue;
		}

		const OpenH264Version found = version();
		m_version = std::format("{}.{}.{}", found.uMajor, found.uMinor, found.uRevision);
		if (static_cast<int>(found.uMajor) != SupportedMajorVersion){
			errors += (errors.empty() ? "" : "; ") + std::format("'{}' is OpenH264 {}, {}.x is needed", path, m_version, SupportedMajorVersion);
			m_library.Unload();
			continue;
		}

		Log("OpenH264 {} loaded from {}", m_version, path);
		return true;
	}

	m_create = nullptr;
	m_destroy = nullptr;
	error = std::format("OpenH264: {}", errors.empty() ? "no library" : errors);
	return false;
}

bool OpenH264Encoder::Init(IScreenCapture& /*capture*/, const Config& config, FrameHandler handler, std::string& error)
{
	Shutdown();
	if (!LoadEncoderLibrary(error)){
		return false;
	}

	if (m_create(&m_encoder) != 0 || m_encoder == nullptr){
		error = "OpenH264: cannot create the encoder";
		m_encoder = nullptr;
		return false;
	}

	int traceLevel = WELS_LOG_QUIET;
	m_encoder->SetOption(ENCODER_OPTION_TRACE_LEVEL, &traceLevel);

	SEncParamBase parameters{};
	parameters.iUsageType = SCREEN_CONTENT_REAL_TIME;
	parameters.iPicWidth = config.width;
	parameters.iPicHeight = config.height;
	parameters.iTargetBitrate = static_cast<int>(config.bitrate);
	parameters.iRCMode = RC_BITRATE_MODE;
	parameters.fMaxFrameRate = static_cast<float>(config.fps);
	const int result = m_encoder->Initialize(&parameters);
	if (result != cmResultSuccess){
		error = std::format("OpenH264: initialization failed ({}) for {}x{}", result, config.width, config.height);
		Shutdown();
		return false;
	}

	int format = videoFormatI420;
	m_encoder->SetOption(ENCODER_OPTION_DATAFORMAT, &format);
	// A skipped frame would leave the viewer on an old picture until the next change.
	bool frameSkip = false;
	m_encoder->SetOption(ENCODER_OPTION_RC_FRAME_SKIP, &frameSkip);

	m_config = config;
	m_handler = std::move(handler);
	m_image.Resize(config.width, config.height);
	m_output = std::make_unique<Output>();
	m_encodeErrorLogged = false;

	Log("Encoder: {} ({}x{}, {} fps, {} kbps)", Name(), config.width, config.height, config.fps, config.bitrate / 1000);
	return true;
}

void OpenH264Encoder::Shutdown()
{
	if (m_encoder != nullptr){
		m_encoder->Uninitialize();
		m_destroy(m_encoder);
		m_encoder = nullptr;
	}
	m_handler = nullptr;
}

bool OpenH264Encoder::Encode(IScreenCapture& capture, int64_t captureTicks, bool keyFrame)
{
	if (m_encoder == nullptr){
		return false;
	}
	const CpuFrame frame = capture.LatestCpuFrame();
	if (frame.data == nullptr || frame.width < m_config.width || frame.height < m_config.height){
		if (frame.data != nullptr && !m_encodeErrorLogged){
			// Downscaling only: the pipeline restarts the encoder when the screen size changes.
			Log("OpenH264: image {}x{} is smaller than {}x{}", frame.width, frame.height, m_config.width, m_config.height);
			m_encodeErrorLogged = true;
		}
		return false;
	}

	const int64_t startTicks = clock::TicksNow();
	ConvertToI420(frame, m_image, m_scaled);

	if (keyFrame){
		m_encoder->ForceIntraFrame(true);
	}

	SSourcePicture picture{};
	picture.iColorFormat = videoFormatI420;
	picture.iPicWidth = m_image.Width();
	picture.iPicHeight = m_image.Height();
	picture.iStride[0] = m_image.YStride();
	picture.iStride[1] = m_image.UvStride();
	picture.iStride[2] = m_image.UvStride();
	picture.pData[0] = m_image.Y();
	picture.pData[1] = m_image.U();
	picture.pData[2] = m_image.V();
	picture.uiTimeStamp = static_cast<long long>(clock::TicksToMs(captureTicks));

	SFrameBSInfo& output = m_output->info;
	output = {};
	const int result = m_encoder->EncodeFrame(&picture, &output);
	if (result != cmResultSuccess){
		if (!m_encodeErrorLogged){
			Log("OpenH264: encoding failed ({})", result);
			m_encodeErrorLogged = true;
		}
		return false;
	}
	if (output.eFrameType == videoFrameTypeSkip || output.eFrameType == videoFrameTypeInvalid){
		// Nothing to send; a key frame asked for comes with the next image.
		return !keyFrame;
	}

	EncodedFrame encoded;
	encoded.keyFrame = output.eFrameType == videoFrameTypeIDR;
	encoded.captureTicks = captureTicks;
	for (int layer = 0; layer < output.iLayerNum; ++layer){
		const SLayerBSInfo& layerInfo = output.sLayerInfo[layer];
		size_t size = 0;
		for (int nal = 0; nal < layerInfo.iNalCount; ++nal){
			size += static_cast<size_t>(layerInfo.pNalLengthInByte[nal]);
		}
		// NAL units of a layer follow each other in its buffer, each with a start code.
		const auto* bytes = reinterpret_cast<const std::byte*>(layerInfo.pBsBuf);
		encoded.data.insert(encoded.data.end(), bytes, bytes + size);
	}
	encoded.encodeMs = clock::TicksToMs(clock::TicksNow() - startTicks);

	if (!encoded.data.empty() && m_handler){
		m_handler(std::move(encoded));
	}
	return true;
}

void OpenH264Encoder::SetBitrate(uint32_t bitrate)
{
	if (m_encoder == nullptr){
		return;
	}
	SBitrateInfo info{};
	info.iLayer = SPATIAL_LAYER_ALL;
	info.iBitrate = static_cast<int>(bitrate);
	m_encoder->SetOption(ENCODER_OPTION_BITRATE, &info);
	m_config.bitrate = bitrate;
}

std::string OpenH264Encoder::Name() const
{
	return m_version.empty() ? std::string("OpenH264") : std::format("OpenH264 {}", m_version);
}

} // namespace desktophost
