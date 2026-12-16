#include "core/search/mft.h"

#include <windows.h>
#include <winioctl.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <limits>
#include <vector>

namespace uf::core::search {
namespace {

constexpr DWORD kBufferSize = 1U << 20U;
constexpr std::uint64_t kHighUsn = 0x7FFFFFFFFFFFFFFFull;

HANDLE open_volume(const std::wstring& device, DWORD& error) {
    HANDLE handle = CreateFileW(device.c_str(), GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                OPEN_EXISTING, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        return INVALID_HANDLE_VALUE;
    }
    error = ERROR_SUCCESS;
    return handle;
}

} // namespace

std::vector<VolumeInfo> enumerate_ntfs_volumes() {
    std::vector<VolumeInfo> volumes;
    const DWORD length = GetLogicalDriveStringsW(0, nullptr);
    if (length == 0) {
        return volumes;
    }
    std::vector<wchar_t> buffer(length + 1, L'\0');
    if (GetLogicalDriveStringsW(static_cast<DWORD>(buffer.size()), buffer.data()) == 0) {
        return volumes;
    }
    const wchar_t* cursor = buffer.data();
    while (*cursor != L'\0') {
        const std::wstring root(cursor);
        cursor += root.size() + 1;
        const UINT type = GetDriveTypeW(root.c_str());
        if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE && type != DRIVE_RAMDISK) {
            continue;
        }
        wchar_t file_system[32]{};
        wchar_t label[256]{};
        DWORD serial = 0;
        DWORD max_component = 0;
        DWORD flags = 0;
        if (GetVolumeInformationW(root.c_str(), label, static_cast<DWORD>(std::size(label)),
                                  &serial, &max_component, &flags, file_system,
                                  static_cast<DWORD>(std::size(file_system))) == FALSE) {
            continue;
        }
        if (_wcsicmp(file_system, L"NTFS") != 0) {
            continue;
        }
        VolumeInfo info;
        info.root = root;
        info.label = label;
        info.serial = serial;
        info.ntfs = true;
        if (root.size() >= 2) {
            info.device = L"\\\\.\\" + root.substr(0, 2);
        }
        volumes.push_back(std::move(info));
    }
    std::sort(volumes.begin(), volumes.end(), [](const VolumeInfo& left, const VolumeInfo& right) {
        return left.root < right.root;
    });
    return volumes;
}

bool query_journal(const std::wstring& device, JournalInfo& info, DWORD& error) {
    HANDLE handle = open_volume(device, error);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    USN_JOURNAL_DATA_V0 data{};
    DWORD returned = 0;
    const BOOL ok = DeviceIoControl(handle, FSCTL_QUERY_USN_JOURNAL, nullptr, 0, &data,
                                    sizeof(data), &returned, nullptr);
    if (ok == FALSE) {
        error = GetLastError();
        CloseHandle(handle);
        return false;
    }
    CloseHandle(handle);
    info.journal_id = data.UsnJournalID;
    info.first_usn = data.FirstUsn;
    info.next_usn = data.NextUsn;
    info.max_usn = data.MaxUsn;
    info.maximum_record_size = data.MaximumSize;
    info.delta_alloc_size = data.AllocationDelta;
    error = ERROR_SUCCESS;
    return true;
}

bool parse_usn_record(const std::uint8_t* data, std::size_t size, ParsedUsnRecord& record,
                      std::size_t& consumed, bool& unsupported_version) {
    consumed = 0;
    if (data == nullptr || size < sizeof(DWORD) + sizeof(WORD) * 2) {
        return false;
    }
    DWORD record_length = 0;
    WORD major = 0;
    std::memcpy(&record_length, data, sizeof(record_length));
    std::memcpy(&major, data + sizeof(DWORD), sizeof(major));
    if (record_length < sizeof(DWORD) + sizeof(WORD) * 2 || record_length > size) {
        return false;
    }
    if (major != 2) {
        unsupported_version = true;
        consumed = record_length;
        return false;
    }
    if (record_length < offsetof(USN_RECORD_V2, FileName)) {
        consumed = record_length;
        return false;
    }
    const auto* raw = reinterpret_cast<const USN_RECORD_V2*>(data);
    const std::size_t name_offset = raw->FileNameOffset;
    const std::size_t name_bytes = raw->FileNameLength;
    if (name_offset < offsetof(USN_RECORD_V2, FileName) || (name_bytes % sizeof(wchar_t)) != 0 ||
        name_offset + name_bytes > record_length) {
        consumed = record_length;
        return false;
    }
    record.frn = raw->FileReferenceNumber;
    record.parent_frn = raw->ParentFileReferenceNumber;
    record.usn = raw->Usn;
    record.reason = raw->Reason;
    record.attributes = raw->FileAttributes;
    record.name.assign(reinterpret_cast<const wchar_t*>(data + name_offset),
                       name_bytes / sizeof(wchar_t));
    consumed = record_length;
    return true;
}

MftResult enumerate_mft(FileIndex& index, std::uint32_t volume_id, const VolumeInfo& volume,
                        const std::function<bool()>& should_stop,
                        const std::function<void(std::uint64_t records)>& progress) {
    MftResult result;
    DWORD error = ERROR_SUCCESS;
    HANDLE handle = open_volume(volume.device, error);
    if (handle == INVALID_HANDLE_VALUE) {
        result.error = error;
        result.access_denied = error == ERROR_ACCESS_DENIED;
        return result;
    }

    MFT_ENUM_DATA_V0 input{};
    input.StartFileReferenceNumber = 0;
    input.LowUsn = 0;
    input.HighUsn = kHighUsn;
    std::vector<std::uint8_t> buffer(kBufferSize);

    for (;;) {
        if (should_stop && should_stop()) {
            result.canceled = true;
            break;
        }
        DWORD returned = 0;
        const BOOL ok = DeviceIoControl(handle, FSCTL_ENUM_USN_DATA, &input, sizeof(input),
                                        buffer.data(), static_cast<DWORD>(buffer.size()),
                                        &returned, nullptr);
        if (ok == FALSE) {
            result.error = GetLastError();
            if (result.error == ERROR_HANDLE_EOF) {
                result.error = ERROR_SUCCESS;
                result.ok = true;
            }
            break;
        }
        if (returned < sizeof(USN)) {
            result.ok = true;
            break;
        }
        USN next = 0;
        std::memcpy(&next, buffer.data(), sizeof(next));
        const std::uint64_t next_value = static_cast<std::uint64_t>(next);
        std::size_t offset = sizeof(USN);
        while (offset + 8 <= returned) {
            ParsedUsnRecord record;
            std::size_t consumed = 0;
            bool unsupported = false;
            if (!parse_usn_record(buffer.data() + offset, returned - offset, record, consumed,
                                  unsupported)) {
                if (unsupported) {
                    result.unsupported_version = true;
                }
                if (consumed == 0) {
                    break;
                }
                offset += consumed;
                continue;
            }
            offset += consumed;
            if (!record.name.empty() && record.name != L"." && record.name != L"..") {
                index.AddRecord(volume_id, record.frn, record.parent_frn, record.name,
                                record.attributes);
                ++result.records;
                if (progress && (result.records % 16384) == 0) {
                    progress(result.records);
                }
            }
        }
        if (next_value == 0 || next_value <= input.StartFileReferenceNumber) {
            result.ok = true;
            break;
        }
        input.StartFileReferenceNumber = next_value;
    }

    CloseHandle(handle);
    if (progress) {
        progress(result.records);
    }
    if (result.canceled) {
        result.ok = false;
    }
    return result;
}

CatchUpResult catch_up(FileIndex& index, std::uint32_t volume_id, const VolumeInfo& volume,
                       std::uint64_t start_usn, const std::function<bool()>& should_stop) {
    CatchUpResult result;
    JournalInfo info;
    DWORD error = ERROR_SUCCESS;
    if (!query_journal(volume.device, info, error)) {
        result.error = error;
        result.access_denied = error == ERROR_ACCESS_DENIED;
        return result;
    }
    result.journal_id = info.journal_id;
    result.next_usn = info.next_usn;
    if (volume.journal_id != 0 && info.journal_id != volume.journal_id) {
        result.needs_rebuild = true;
        result.ok = true;
        return result;
    }
    if (start_usn < info.first_usn) {
        result.needs_rebuild = true;
        result.ok = true;
        return result;
    }
    if (start_usn >= info.next_usn) {
        result.ok = true;
        return result;
    }

    HANDLE handle = open_volume(volume.device, error);
    if (handle == INVALID_HANDLE_VALUE) {
        result.error = error;
        result.access_denied = error == ERROR_ACCESS_DENIED;
        return result;
    }

    READ_USN_JOURNAL_DATA_V0 input{};
    input.StartUsn = start_usn;
    input.ReasonMask = 0xFFFFFFFF;
    input.ReturnOnlyOnClose = FALSE;
    input.Timeout = 0;
    input.BytesToWaitFor = 0;
    input.UsnJournalID = info.journal_id;
    std::vector<std::uint8_t> buffer(kBufferSize);
    std::uint64_t cursor = start_usn;

    for (;;) {
        if (should_stop && should_stop()) {
            result.canceled = true;
            break;
        }
        DWORD returned = 0;
        const BOOL ok = DeviceIoControl(handle, FSCTL_READ_USN_JOURNAL, &input, sizeof(input),
                                        buffer.data(), static_cast<DWORD>(buffer.size()),
                                        &returned, nullptr);
        if (ok == FALSE) {
            result.error = GetLastError();
            if (result.error == ERROR_HANDLE_EOF) {
                result.error = ERROR_SUCCESS;
                result.ok = true;
            } else if (result.error == ERROR_JOURNAL_DELETE_IN_PROGRESS ||
                       result.error == ERROR_JOURNAL_NOT_ACTIVE ||
                       result.error == ERROR_JOURNAL_ENTRY_DELETED) {
                result.needs_rebuild = true;
                result.error = ERROR_SUCCESS;
                result.ok = true;
            }
            break;
        }
        if (returned < sizeof(USN)) {
            result.ok = true;
            break;
        }
        USN next = 0;
        std::memcpy(&next, buffer.data(), sizeof(next));
        const std::uint64_t next_value = static_cast<std::uint64_t>(next);
        std::size_t offset = sizeof(USN);
        while (offset + 8 <= returned) {
            ParsedUsnRecord record;
            std::size_t consumed = 0;
            bool unsupported = false;
            if (!parse_usn_record(buffer.data() + offset, returned - offset, record, consumed,
                                  unsupported)) {
                if (consumed == 0) {
                    break;
                }
                offset += consumed;
                continue;
            }
            offset += consumed;
            if ((record.reason & USN_REASON_FILE_DELETE) != 0) {
                index.RemoveRecord(volume_id, record.frn);
                ++result.applied;
            } else if ((record.reason & (USN_REASON_FILE_CREATE | USN_REASON_RENAME_NEW_NAME |
                                         USN_REASON_HARD_LINK_CHANGE)) != 0) {
                index.AddRecord(volume_id, record.frn, record.parent_frn, record.name,
                                record.attributes);
                ++result.applied;
            }
        }
        if (next_value <= cursor) {
            result.ok = true;
            break;
        }
        cursor = next_value;
        input.StartUsn = next;
        if (returned == sizeof(USN)) {
            result.ok = true;
            break;
        }
    }

    CloseHandle(handle);
    index.ResolvePending();
    result.next_usn = std::max(result.next_usn, cursor);
    if (result.canceled) {
        result.ok = false;
    }
    return result;
}

} // namespace uf::core::search
