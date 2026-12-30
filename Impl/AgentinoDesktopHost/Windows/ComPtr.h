#pragma once

#include <wrl/client.h>

namespace desktophost
{

template <class T>
using ComPtr = Microsoft::WRL::ComPtr<T>;

} // namespace desktophost
