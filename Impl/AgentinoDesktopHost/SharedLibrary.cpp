#include "SharedLibrary.h"

#include <format>

#if defined(_WIN32)
#include "Windows/WinText.h"

#include <windows.h>
#else
#include <dlfcn.h>
#include <limits.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#endif

namespace desktophost
{

SharedLibrary::~SharedLibrary()
{
	Unload();
}

bool SharedLibrary::Load(const std::string& path, std::string& error)
{
	Unload();

#if defined(_WIN32)
	const std::wstring widePath = Widen(path);
	// Dependencies of the library come from its own directory and the system one, not from PATH.
	const HMODULE module = LoadLibraryExW(widePath.c_str(), nullptr,
				LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
	if (module == nullptr){
		error = std::format("cannot load '{}': error {}", path, GetLastError());
		return false;
	}
	m_handle = module;
#else
	m_handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
	if (m_handle == nullptr){
		const char* text = dlerror();
		error = std::format("cannot load '{}': {}", path, text != nullptr ? text : "unknown error");
		return false;
	}
#endif
	return true;
}

void SharedLibrary::Unload()
{
	if (m_handle == nullptr){
		return;
	}
#if defined(_WIN32)
	FreeLibrary(static_cast<HMODULE>(m_handle));
#else
	dlclose(m_handle);
#endif
	m_handle = nullptr;
}

void* SharedLibrary::Symbol(const char* name) const
{
	if (m_handle == nullptr){
		return nullptr;
	}
#if defined(_WIN32)
	return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(m_handle), name));
#else
	return dlsym(m_handle, name);
#endif
}

std::string SharedLibrary::ProgramDirectory()
{
	std::string path;
#if defined(_WIN32)
	std::wstring buffer(MAX_PATH, L'\0');
	for (;;){
		const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
		if (length == 0){
			return {};
		}
		if (length < buffer.size()){
			buffer.resize(length);
			break;
		}
		buffer.resize(buffer.size() * 2);
	}
	path = Narrow(buffer);
	const size_t separator = path.find_last_of("\\/");
#else
#if defined(__APPLE__)
	uint32_t size = 0;
	_NSGetExecutablePath(nullptr, &size);
	std::string buffer(size, '\0');
	if (_NSGetExecutablePath(buffer.data(), &size) != 0){
		return {};
	}
	char resolved[PATH_MAX];
	path = realpath(buffer.c_str(), resolved) != nullptr ? resolved : buffer.c_str();
#else
	char buffer[PATH_MAX];
	const ssize_t length = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
	if (length <= 0){
		return {};
	}
	path.assign(buffer, static_cast<size_t>(length));
#endif
	const size_t separator = path.find_last_of('/');
#endif
	return separator == std::string::npos ? std::string() : path.substr(0, separator + 1);
}

} // namespace desktophost
