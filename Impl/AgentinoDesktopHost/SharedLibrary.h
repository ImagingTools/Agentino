#pragma once

#include <string>

namespace desktophost
{

/// A shared library (DLL, .so, .dylib) loaded at run time.
class SharedLibrary
{
public:
	SharedLibrary() = default;
	~SharedLibrary();

	SharedLibrary(const SharedLibrary&) = delete;
	SharedLibrary& operator=(const SharedLibrary&) = delete;

	/**
		Loads the library.
		\param path UTF-8. On Windows only a full path: the search order of LoadLibrary would let
		the current directory or PATH supply a library to a helper running as LocalSystem.
	*/
	bool Load(const std::string& path, std::string& error);
	void Unload();
	bool IsLoaded() const { return m_handle != nullptr; }
	/// Address of an exported symbol, null if there is none.
	void* Symbol(const char* name) const;

	/// Directory of the running program with a trailing separator, UTF-8.
	static std::string ProgramDirectory();

private:
	void* m_handle = nullptr;
};

} // namespace desktophost
