#include "platform/windows/win32_error.h"
#include "core/text/localization.h"

#include <comdef.h>

namespace uf::platform {
namespace {

void trim_message(std::wstring& message) {
    while (!message.empty() && (message.back() == L'\r' || message.back() == L'\n' ||
                                message.back() == L' ' || message.back() == L'.')) {
        message.pop_back();
    }
}

} // namespace

std::wstring format_win32_error(DWORD error_code) {
    // The interface is English. Map the errors users actually hit instead of
    // surfacing FormatMessage's system-language text.
    switch (error_code) {
    case ERROR_FILE_NOT_FOUND:
        return core::tr(L"The item could not be found");
    case ERROR_PATH_NOT_FOUND:
        return core::tr(L"The folder could not be found");
    case ERROR_ACCESS_DENIED:
        return core::tr(L"Access was denied");
    case ERROR_INVALID_HANDLE:
        return core::tr(L"The folder handle is not valid");
    case ERROR_NOT_ENOUGH_MEMORY:
    case ERROR_OUTOFMEMORY:
        return core::tr(L"There is not enough memory");
    case ERROR_INVALID_DRIVE:
        return core::tr(L"The drive is not available");
    case ERROR_NOT_READY:
        return core::tr(L"The drive is not ready");
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
        return core::tr(L"The item is in use by another program");
    case ERROR_FILE_EXISTS:
        return core::tr(L"The file already exists");
    case ERROR_INVALID_NAME:
    case ERROR_BAD_PATHNAME:
        return core::tr(L"The path contains invalid characters");
    case ERROR_DIRECTORY:
        return core::tr(L"The path is not a folder");
    case ERROR_FILENAME_EXCED_RANGE:
        return core::tr(L"The path is too long");
    case ERROR_DISK_FULL:
        return core::tr(L"There is not enough space on the disk");
    case ERROR_WRITE_PROTECT:
        return core::tr(L"The disk is write-protected");
    case ERROR_BAD_NETPATH:
        return core::tr(L"The network path could not be found");
    case ERROR_NETWORK_ACCESS_DENIED:
        return core::tr(L"Network access was denied");
    case ERROR_CANCELLED:
    case ERROR_OPERATION_ABORTED:
    case ERROR_REQUEST_ABORTED:
        return core::tr(L"The operation was cancelled");
    case ERROR_INVALID_PARAMETER:
        return core::tr(L"The request was not valid");
    case ERROR_TOO_MANY_OPEN_FILES:
        return core::tr(L"Too many files are open");
    case ERROR_GEN_FAILURE:
        return core::tr(L"The device reported an error");
    case ERROR_NETNAME_DELETED:
        return core::tr(L"The network connection was lost");
    case ERROR_DEVICE_NOT_CONNECTED:
        return core::tr(L"The device is not connected");
    case ERROR_UNRECOGNIZED_VOLUME:
        return core::tr(L"The volume is not recognized");
    case WAIT_TIMEOUT:
        return core::tr(L"The operation timed out");
    default:
        break;
    }

    wchar_t* buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, error_code, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US),
        reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
    std::wstring message;
    if (length != 0 && buffer != nullptr) {
        message.assign(buffer, length);
        LocalFree(buffer);
        trim_message(message);
    }
    if (message.empty()) {
        message = core::tr(L"Windows error {}", { std::to_wstring(error_code) });
    }
    return message;
}

std::wstring format_hresult(HRESULT result) {
    if (HRESULT_FACILITY(result) == FACILITY_WIN32) {
        return format_win32_error(HRESULT_CODE(result));
    }

    switch (result) {
    case E_OUTOFMEMORY:
        return core::tr(L"There is not enough memory");
    case E_ACCESSDENIED:
        return core::tr(L"Access was denied");
    case E_INVALIDARG:
    case E_POINTER:
        return core::tr(L"The request was not valid");
    case E_NOTIMPL:
        return core::tr(L"The operation is not supported");
    case E_FAIL:
        return core::tr(L"The operation failed");
    case CO_E_NOTINITIALIZED:
        return core::tr(L"The Windows component library was not initialized");
    case REGDB_E_CLASSNOTREG:
        return core::tr(L"A required component is not registered");
    case static_cast<HRESULT>(0x8899000C): // D2DERR_RECREATE_TARGET
        return core::tr(L"The graphics device was lost");
    default:
        break;
    }

    wchar_t* buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, static_cast<DWORD>(result), MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US),
        reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
    std::wstring message;
    if (length != 0 && buffer != nullptr) {
        message.assign(buffer, length);
        LocalFree(buffer);
        trim_message(message);
    }
    if (message.empty()) {
        wchar_t code[32]{};
        swprintf_s(code, L"0x%08X", static_cast<unsigned int>(result));
        message = code;
    }
    return message;
}

} // namespace uf::platform
