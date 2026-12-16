#include "core/search/index.h"
#include "core/search/exclusions.h"
#include "core/search/folder_index.h"
#include "core/search/mft.h"
#include "core/search/query.h"
#include "core/storage/settings.h"
#include "core/text/format.h"
#include "core/text/localization.h"

#include <windows.h>
#include <objbase.h>
#include <winioctl.h>

#include <cstdio>
#include <cstring>
#include <algorithm>
#include <string>
#include <vector>

namespace {

int g_failures = 0;
int g_checks = 0;

void check(bool condition, const char* expression, const char* file, int line) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL %s:%d: %s\n", file, line, expression);
    }
}

#define CHECK(expression) check((expression), #expression, __FILE__, __LINE__)

void test_query_parser() {
    using namespace uf::core::search;
    const Query query = parse_query(L"report ext:png,jpg path:Documents !draft");
    CHECK(query.terms.size() == 2);
    CHECK(query.terms.size() == 2 && query.terms[0].text == L"report");
    CHECK(query.terms.size() == 2 && query.terms[1].text == L"draft" && query.terms[1].negative);
    CHECK(query.extensions.size() == 2);
    CHECK(query.extensions.size() == 2 && query.extensions[0] == L"png");
    CHECK(query.paths.size() == 1 && query.paths[0] == L"documents");

    const Query typed = parse_query(L"folder: file: type:app");
    CHECK(typed.apps_only);
    CHECK(!typed.folders_only && !typed.files_only);

    const Query quoted = parse_query(L"\"annual report\" ext:.pdf");
    CHECK(quoted.terms.size() == 1 && quoted.terms[0].text == L"annual report");
    CHECK(quoted.extensions.size() == 1 && quoted.extensions[0] == L"pdf");

    const Query drive = parse_query(L"in:c:\\");
    CHECK(drive.drives.size() == 1 && drive.drives[0] == L"c:");

    const Query folder_named = parse_query(L"folder:Documents");
    CHECK(folder_named.folders_only && !folder_named.files_only);
    const Query file_named = parse_query(L"file:report");
    CHECK(file_named.files_only && !file_named.folders_only);
}

void test_matching() {
    using namespace uf::core::search;
    const Query query = parse_query(L"report");
    int score = 0;
    CHECK(name_matches(L"Annual Report.pdf", query, &score));
    CHECK(score > 0);
    CHECK(!name_matches(L"Budget.xlsx", query, &score));

    const Query negative = parse_query(L"report !draft");
    CHECK(name_matches(L"Report final.pdf", negative, &score));
    CHECK(!name_matches(L"Report draft.pdf", negative, &score));

    const Query ext = parse_query(L"ext:png;jpg");
    CHECK(name_matches(L"photo.PNG", ext, &score));
    CHECK(!name_matches(L"photo.gif", ext, &score));
}

void fill_index(uf::core::search::FileIndex& index) {
    using namespace uf::core::search;
    VolumeInfo volume;
    volume.root = L"C:\\";
    volume.device = L"\\\\.\\C:";
    volume.label = L"System";
    volume.serial = 1234;
    volume.ntfs = true;
    const std::uint32_t id = index.AddVolume(volume);
    index.AddRecord(id, 10, 5, L"Users", FILE_ATTRIBUTE_DIRECTORY);
    index.AddRecord(id, 11, 10, L"Ada", FILE_ATTRIBUTE_DIRECTORY);
    index.AddRecord(id, 12, 11, L"Documents", FILE_ATTRIBUTE_DIRECTORY);
    index.AddRecord(id, 13, 12, L"Annual Report.pdf", FILE_ATTRIBUTE_ARCHIVE);
    index.AddRecord(id, 14, 12, L"Budget.xlsx", FILE_ATTRIBUTE_ARCHIVE);
    index.AddRecord(id, 15, 12, L"Draft Report.docx", FILE_ATTRIBUTE_ARCHIVE);
    index.AddRecord(id, 16, 11, L"secret.txt", FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_ARCHIVE);
    index.Finalize();
}

void test_index_search() {
    using namespace uf::core::search;
    FileIndex index;
    fill_index(index);
    CHECK(index.counts().files == 4);
    CHECK(index.counts().folders == 3);
    CHECK(index.counts().roots == 1);

    const Query query = parse_query(L"report");
    const SearchResults results = index.Search(query, Filter::All, SortMode::Relevance, 10, false, 1);
    CHECK(results.items.size() == 2);
    CHECK(results.total_matches == 2);
    CHECK(!results.items.empty() && results.items[0].folder == false);
    CHECK(!results.items.empty() &&
          (results.items[0].name == L"Annual Report.pdf" ||
           results.items[0].name == L"Draft Report.docx"));

    const Query path = parse_query(L"path:Documents ext:pdf");
    const SearchResults path_results =
        index.Search(path, Filter::All, SortMode::Relevance, 10, false, 2);
    CHECK(path_results.items.size() == 1);
    CHECK(!path_results.items.empty() &&
          path_results.items[0].path == L"C:\\Users\\Ada\\Documents\\Annual Report.pdf");
    CHECK(!path_results.items.empty() &&
          path_results.items[0].location == L"C:\\Users\\Ada\\Documents");

    const Query hidden = parse_query(L"secret");
    const SearchResults hidden_results =
        index.Search(hidden, Filter::All, SortMode::Relevance, 10, false, 3);
    CHECK(hidden_results.items.empty());
    const SearchResults hidden_visible =
        index.Search(hidden, Filter::All, SortMode::Relevance, 10, true, 4);
    CHECK(hidden_visible.items.size() == 1);

    const Query folder = parse_query(L"folder:");
    const SearchResults folder_results =
        index.Search(folder, Filter::All, SortMode::Relevance, 10, false, 5);
    CHECK(!folder_results.items.empty());
    for (const SearchResultItem& item : folder_results.items) {
        CHECK(item.folder);
    }

    const Query folder_named = parse_query(L"folder:Documents");
    const SearchResults folder_named_results =
        index.Search(folder_named, Filter::All, SortMode::Relevance, 10, false, 6);
    CHECK(folder_named_results.items.size() == 1 && folder_named_results.items[0].folder);

    const Query file_named = parse_query(L"file:users");
    const SearchResults file_named_results =
        index.Search(file_named, Filter::All, SortMode::Relevance, 10, false, 7);
    CHECK(file_named_results.items.empty());
}

void test_exclusions() {
    using namespace uf::core::search;
    CHECK(normalize_exclusion_folder(L"C:/Users/Ada/Documents/") ==
          L"c:\\users\\ada\\documents");
    CHECK(normalize_exclusion_folder(L"\"C:\\Users\\Ada\\Documents\"") ==
          L"c:\\users\\ada\\documents");
    CHECK(normalize_exclusion_folder(L"relative\\path").empty());
    CHECK(normalize_exclusion_pattern(L"*.TMP") == L"*.tmp");
    CHECK(normalize_exclusion_pattern(L"node_modules") == L"node_modules");
    CHECK(normalize_exclusion_pattern(L"src\\*.tmp").empty());

    uf::core::Settings settings;
    settings.excluded_folders = { L"C:\\Users\\Ada\\Documents",
                                  L"C:/Users/Ada/Documents/" };
    settings.excluded_patterns = { L"*.tmp", L"node_modules", L"*.TMP" };
    settings.exclude_hidden = true;
    const ExclusionRules rules = exclusion_rules(settings);
    CHECK(rules.folders.size() == 1);
    CHECK(rules.patterns.size() == 2);
    CHECK(rules.hidden);
    CHECK(path_is_excluded(L"C:\\Users\\Ada\\Documents\\Annual Report.pdf", rules));
    CHECK(path_is_excluded(L"C:\\Users\\Ada\\Documents", rules));
    CHECK(!path_is_excluded(L"C:\\Users\\Ada\\DocumentsX\\Annual Report.pdf", rules));
    CHECK(name_is_excluded(L"scratch.tmp", rules));
    CHECK(!name_is_excluded(L"scratch.txt", rules));
    CHECK(item_is_excluded(L"secret.txt", L"C:\\Users\\Ada\\secret.txt", true, false, rules));
    CHECK(!item_is_excluded(L"notes.txt", L"C:\\Other\\notes.txt", false, false, rules));

    ExclusionRules reordered = rules;
    std::reverse(reordered.patterns.begin(), reordered.patterns.end());
    CHECK(exclusion_signature(reordered) == exclusion_signature(rules));

    FileIndex index;
    fill_index(index);
    const Query report = parse_query(L"report");
    const SearchResults none =
        index.Search(report, Filter::All, SortMode::Relevance, 10, false, 20, rules);
    CHECK(none.items.empty());
    CHECK(none.total_matches == 0);

    ExclusionRules pattern_only;
    pattern_only.patterns = { L"*.pdf" };
    const SearchResults docx =
        index.Search(report, Filter::All, SortMode::Relevance, 10, false, 21, pattern_only);
    CHECK(docx.items.size() == 1);
    CHECK(!docx.items.empty() && docx.items[0].name == L"Draft Report.docx");

    ExclusionRules hidden_only;
    hidden_only.hidden = true;
    const Query secret = parse_query(L"secret");
    const SearchResults hidden =
        index.Search(secret, Filter::All, SortMode::Relevance, 10, true, 22, hidden_only);
    CHECK(hidden.items.empty());

    ExclusionRules ancestor;
    ancestor.patterns = { L"ada" };
    const Query everything = parse_query(L"report");
    const SearchResults under_ada =
        index.Search(everything, Filter::All, SortMode::Relevance, 10, false, 23, ancestor);
    CHECK(under_ada.items.empty());

    ExclusionRules drive_root;
    drive_root.folders = { normalize_exclusion_folder(L"C:\\") };
    CHECK(drive_root.folders.size() == 1 &&
          drive_root.folders[0] == L"c:\\");
    CHECK(path_is_excluded(L"C:\\Users\\Ada\\Documents\\Annual Report.pdf", drive_root));
}

void test_exclusion_settings_roundtrip() {
    wchar_t temporary_path[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temporary_path);
    const std::wstring path =
        std::wstring(temporary_path) + L"unforgettable-search-settings-test.ini";
    uf::core::Settings settings;
    settings.exclude_hidden = true;
    settings.exclude_system = true;
    settings.excluded_folders = { L"C:\\Users\\Ada\\Cache" };
    settings.excluded_patterns = { L"*.tmp", L"node_modules" };
    uf::core::save_settings(path, settings);
    const uf::core::Settings loaded = uf::core::load_settings(path);
    CHECK(loaded.exclude_hidden);
    CHECK(loaded.exclude_system);
    CHECK(loaded.excluded_folders.size() == 1 &&
          loaded.excluded_folders[0] == L"C:\\Users\\Ada\\Cache");
    CHECK(loaded.excluded_patterns.size() == 2 &&
          loaded.excluded_patterns[0] == L"*.tmp" &&
          loaded.excluded_patterns[1] == L"node_modules");
    DeleteFileW(path.c_str());
}

void test_folder_scan_exclusions() {
    using namespace uf::core::search;
    wchar_t temporary_path[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temporary_path);
    const std::wstring root = std::wstring(temporary_path) + L"us-exclude-test-" +
                              std::to_wstring(GetCurrentProcessId());
    const std::wstring keep = root + L"\\keep";
    const std::wstring skip = root + L"\\skip";
    CreateDirectoryW(root.c_str(), nullptr);
    CreateDirectoryW(keep.c_str(), nullptr);
    CreateDirectoryW(skip.c_str(), nullptr);
    const auto touch = [](const std::wstring& file) {
        HANDLE handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle != INVALID_HANDLE_VALUE) {
            CloseHandle(handle);
        }
    };
    const std::wstring notes = keep + L"\\notes.txt";
    const std::wstring scratch = keep + L"\\scratch.tmp";
    const std::wstring report = skip + L"\\hidden-report.pdf";
    touch(notes);
    touch(scratch);
    touch(report);

    FileIndex index;
    ExclusionRules rules;
    rules.patterns = { L"*.tmp" };
    rules.folders = { normalize_exclusion_folder(skip) };
    const FolderScanResult result =
        scan_folders(index, { root }, rules, [] { return false; }, {});
    index.FinalizePaths();
    CHECK(result.files == 1);
    CHECK(result.excluded == 2);
    const Query query = parse_query(L"notes");
    const SearchResults results =
        index.Search(query, Filter::All, SortMode::Relevance, 10, false, 1, rules);
    CHECK(results.items.size() == 1);
    CHECK(!results.items.empty() && results.items[0].name == L"notes.txt");
    const Query report_query = parse_query(L"report");
    const SearchResults report_results =
        index.Search(report_query, Filter::All, SortMode::Relevance, 10, false, 2, rules);
    CHECK(report_results.items.empty());

    DeleteFileW(notes.c_str());
    DeleteFileW(scratch.c_str());
    DeleteFileW(report.c_str());
    RemoveDirectoryW(keep.c_str());
    RemoveDirectoryW(skip.c_str());
    RemoveDirectoryW(root.c_str());
}

void test_cache_roundtrip() {
    using namespace uf::core::search;
    FileIndex index;
    fill_index(index);
    wchar_t temporary_path[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temporary_path);
    const std::wstring cache =
        std::wstring(temporary_path) + L"unforgettable-search-test.usidx";
    CHECK(index.Save(cache));

    FileIndex loaded;
    CHECK(loaded.Load(cache));
    CHECK(loaded.counts().files == index.counts().files);
    CHECK(loaded.counts().folders == index.counts().folders);
    const Query query = parse_query(L"budget");
    const SearchResults results =
        loaded.Search(query, Filter::All, SortMode::Relevance, 10, false, 1);
    CHECK(results.items.size() == 1);
    CHECK(!results.items.empty() &&
          results.items[0].path == L"C:\\Users\\Ada\\Documents\\Budget.xlsx");
    DeleteFileW(cache.c_str());
}

std::vector<std::uint8_t> make_usn_record(std::uint64_t frn, std::uint64_t parent,
                                          const wchar_t* name) {
    const std::wstring text(name);
    const std::size_t header = offsetof(USN_RECORD_V2, FileName);
    const std::size_t bytes = header + text.size() * sizeof(wchar_t);
    const std::size_t aligned = (bytes + 7) & ~std::size_t(7);
    std::vector<std::uint8_t> buffer(aligned, 0);
    auto* record = reinterpret_cast<USN_RECORD_V2*>(buffer.data());
    record->RecordLength = static_cast<DWORD>(aligned);
    record->MajorVersion = 2;
    record->MinorVersion = 0;
    record->FileReferenceNumber = frn;
    record->ParentFileReferenceNumber = parent;
    record->Reason = USN_REASON_FILE_CREATE;
    record->FileAttributes = FILE_ATTRIBUTE_ARCHIVE;
    record->FileNameLength = static_cast<WORD>(text.size() * sizeof(wchar_t));
    record->FileNameOffset = static_cast<WORD>(header);
    std::memcpy(buffer.data() + header, text.data(), text.size() * sizeof(wchar_t));
    return buffer;
}

void test_usn_parser() {
    using namespace uf::core::search;
    const std::vector<std::uint8_t> buffer = make_usn_record(42, 5, L"notes.txt");
    ParsedUsnRecord record;
    std::size_t consumed = 0;
    bool unsupported = false;
    CHECK(parse_usn_record(buffer.data(), buffer.size(), record, consumed, unsupported));
    CHECK(record.frn == 42);
    CHECK(record.parent_frn == 5);
    CHECK(record.name == L"notes.txt");
    CHECK(consumed == buffer.size());
    CHECK(!unsupported);

    CHECK(!parse_usn_record(nullptr, 0, record, consumed, unsupported));
}

void test_format_and_localization() {
    CHECK(uf::core::format_file_size(0) == L"0 B");
    CHECK(uf::core::format_file_size(1024) == L"1.00 KB");
    CHECK(uf::core::shorten_path(L"C:\\Users\\Ada\\Documents\\Annual Report.pdf", 24)
              .starts_with(L"C:\\"));
    uf::core::set_language(uf::core::Language::Spanish);
    CHECK(uf::core::tr(L"Open") == L"Abrir");
    uf::core::set_language(uf::core::Language::English);
    CHECK(uf::core::tr(L"Open") == L"Open");
}

} // namespace

int main() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    test_query_parser();
    test_matching();
    test_index_search();
    test_exclusions();
    test_exclusion_settings_roundtrip();
    test_folder_scan_exclusions();
    test_cache_roundtrip();
    test_usn_parser();
    test_format_and_localization();
    CoUninitialize();
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
