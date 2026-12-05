#include "mod_archive.hpp"

#include "ui_text.hpp"

#include <Windows.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <set>
#include <string_view>

#include "miniz.h"
#include "7z.h"
#include "7zAlloc.h"
#include "7zCrc.h"
#include "7zFile.h"
#include "unrar/dll.hpp"

namespace fallout76::modBrowser {
namespace {

constexpr const char* kPasswordError = "Archive is password protected";

std::string passwordError()
{
    return uiText("msg_password", kPasswordError);
}

std::string notAnArchiveError()
{
    return uiText("msg_not_archive", "Not a ZIP, 7z or RAR archive");
}
constexpr const char* kOpenError = "Could not open the archive file";
constexpr std::size_t kWriteChunk = 64u * 1024u * 1024u;

// ---------------------------------------------------------------- text

std::string wideToUtf8(const wchar_t* text, std::size_t length)
{
    if (length == 0)
        return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, static_cast<int>(length), nullptr, 0,
        nullptr, nullptr);
    std::string utf8(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, static_cast<int>(length), utf8.data(), size, nullptr,
        nullptr);
    return utf8;
}

// Returns false when the text is not valid in the code page.
bool codePageToWide(UINT codePage, const std::string& text, std::wstring& wide)
{
    wide.clear();
    if (text.empty())
        return true;
    const DWORD flags = codePage == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0;
    const int size = MultiByteToWideChar(codePage, flags, text.data(), static_cast<int>(text.size()),
        nullptr, 0);
    if (size <= 0)
        return false;
    wide.resize(static_cast<std::size_t>(size));
    MultiByteToWideChar(codePage, flags, text.data(), static_cast<int>(text.size()), wide.data(),
        size);
    return true;
}

std::string lowerAscii(std::string text)
{
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

bool endsWithNoCase(const std::string& text, const char* suffix)
{
    const std::size_t length = std::strlen(suffix);
    return text.size() >= length && lowerAscii(text.substr(text.size() - length)) == suffix;
}

bool startsWithNoCase(const std::string& text, const char* prefix)
{
    const std::size_t length = std::strlen(prefix);
    return text.size() >= length && lowerAscii(text.substr(0, length)) == lowerAscii(prefix);
}

// Entry names come from the archive and are not trusted. Only the base name is
// ever used as a file name, so this checks the base name for what Windows cannot
// create, and the whole path for ".." components, ':' and control characters.
// Returns the reason the name is unusable, or empty.
std::string checkEntryName(const std::string& path, std::string& baseName)
{
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = path.find_first_of("/\\", start);
        const std::size_t length = (end == std::string::npos ? path.size() : end) - start;
        if (path.compare(start, length, "..") == 0)
            return "the path contains \"..\"";
        if (end == std::string::npos)
            break;
        start = end + 1;
    }
    baseName = path.substr(start);

    for (const char c : path) {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F)
            return "the path contains a control character";
        if (c == ':')
            return "the path contains ':'";
    }
    if (baseName.empty() || baseName == ".")
        return "the file name is empty";
    if (baseName.find_first_of("<>\"|?*") != std::string::npos)
        return "the file name contains a character Windows does not allow";

    // CON.ba2, NUL.ba2 and similar open a device instead of creating a file.
    static const char* const devices[] = {"con", "prn", "aux", "nul", "com1", "com2", "com3",
        "com4", "com5", "com6", "com7", "com8", "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5",
        "lpt6", "lpt7", "lpt8", "lpt9"};
    const std::string stem = lowerAscii(baseName.substr(0, baseName.find('.')));
    for (const char* device : devices) {
        if (stem == device)
            return "the file name is a Windows device name";
    }
    return {};
}

// Archives made on macOS can hold a "__MACOSX" folder and "._<name>" resource fork files next to each file.
// They are not part of the mod.
bool isAppleDoubleJunk(const std::string& path)
{
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = path.find_first_of("/\\", start);
        const std::string_view part =
            std::string_view{path}.substr(start, (end == std::string::npos ? path.size() : end) - start);
        if (part == "__MACOSX")
            return true;
        if (end == std::string::npos)
            return part.starts_with("._");
        start = end + 1;
    }
}

std::string describeBadName(const std::string& path, const std::string& reason)
{
    return "Archive entry \"" + path + "\" cannot be installed: " + reason;
}

// ---------------------------------------------------------------- files

class FileHandle {
public:
    FileHandle() = default;
    FileHandle(const FileHandle&) = delete;
    FileHandle& operator=(const FileHandle&) = delete;
    ~FileHandle() { close(); }

    bool openForRead(const std::wstring& path)
    {
        close();
        handle_ = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        return handle_ != INVALID_HANDLE_VALUE;
    }

    bool openForWrite(const std::wstring& path)
    {
        close();
        handle_ = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        return handle_ != INVALID_HANDLE_VALUE;
    }

    bool write(const void* data, std::size_t size)
    {
        const char* bytes = static_cast<const char*>(data);
        while (size > 0) {
            const DWORD chunk = static_cast<DWORD>(std::min(size, kWriteChunk));
            DWORD written = 0;
            if (!WriteFile(handle_, bytes, chunk, &written, nullptr) || written != chunk)
                return false;
            bytes += chunk;
            size -= chunk;
        }
        return true;
    }

    bool close()
    {
        if (handle_ == INVALID_HANDLE_VALUE)
            return true;
        const bool closed = CloseHandle(handle_) != 0;
        handle_ = INVALID_HANDLE_VALUE;
        return closed;
    }

    [[nodiscard]] HANDLE get() const noexcept { return handle_; }

    [[nodiscard]] std::uint64_t size() const
    {
        LARGE_INTEGER size{};
        return GetFileSizeEx(handle_, &size) ? static_cast<std::uint64_t>(size.QuadPart) : 0;
    }

private:
    HANDLE handle_ = INVALID_HANDLE_VALUE;
};

void createDirectories(const std::wstring& directory)
{
    for (std::size_t i = 3; i < directory.size(); ++i) {
        if (directory[i] == L'\\' || directory[i] == L'/')
            CreateDirectoryW(directory.substr(0, i).c_str(), nullptr);
    }
    CreateDirectoryW(directory.c_str(), nullptr);
}

// The files of one extractArchiveFiles call. Each is written as "<name>.partial"
// and renamed by commit(). Anything not committed is deleted by the destructor.
class OutputFiles {
public:
    explicit OutputFiles(std::wstring directory) : directory_(std::move(directory))
    {
        while (directory_.size() > 3 && (directory_.back() == L'\\' || directory_.back() == L'/'))
            directory_.pop_back();
    }
    OutputFiles(const OutputFiles&) = delete;
    OutputFiles& operator=(const OutputFiles&) = delete;
    ~OutputFiles() { discard(); }

    // Reserves the file for entry `entryIndex`. Returns the error text, or empty
    // and the path of the partial file.
    std::string add(std::size_t entryIndex, const std::string& baseName, std::wstring& partialPath)
    {
        if (!lowerNames_.insert(lowerAscii(baseName)).second)
            return "The archive entries to extract share the file name \"" + baseName + "\"";
        std::wstring wideName;
        if (!codePageToWide(CP_UTF8, baseName, wideName))
            return "The file name \"" + baseName + "\" is not valid UTF-8";
        createDirectories(directory_);
        Item item;
        item.entryIndex = entryIndex;
        item.finalPath = directory_ + L"\\" + wideName;
        item.partialPath = item.finalPath + L".partial";
        DeleteFileW(item.partialPath.c_str());
        partialPath = item.partialPath;
        items_.push_back(std::move(item));
        return {};
    }

    // Renames every partial file. The written paths are in ascending entry order.
    std::string commit(std::vector<std::wstring>& written)
    {
        std::sort(items_.begin(), items_.end(),
            [](const Item& a, const Item& b) { return a.entryIndex < b.entryIndex; });
        for (Item& item : items_) {
            // UnRAR copies the attributes of the archived file (READONLY, for one); a read-only file
            // cannot be replaced or deleted later.
            SetFileAttributesW(item.partialPath.c_str(), FILE_ATTRIBUTE_NORMAL);
            SetFileAttributesW(item.finalPath.c_str(), FILE_ATTRIBUTE_NORMAL);
            if (!MoveFileExW(item.partialPath.c_str(), item.finalPath.c_str(),
                    MOVEFILE_REPLACE_EXISTING)) {
                const std::string name = wideToUtf8(item.finalPath.c_str(), item.finalPath.size());
                discard();
                return "Could not create " + name;
            }
            item.renamed = true;
        }
        for (const Item& item : items_)
            written.push_back(item.finalPath);
        items_.clear();
        return {};
    }

    void discard()
    {
        for (const Item& item : items_) {
            DeleteFileW(item.partialPath.c_str());
            if (item.renamed)
                DeleteFileW(item.finalPath.c_str());
        }
        items_.clear();
    }

private:
    struct Item {
        std::size_t entryIndex = 0;
        std::wstring finalPath;
        std::wstring partialPath;
        bool renamed = false;
    };

    std::wstring directory_;
    std::vector<Item> items_;
    std::set<std::string> lowerNames_;
};

// ---------------------------------------------------------------- format detection

ArchiveFormat detectFormat(FileHandle& file)
{
    unsigned char head[8] = {};
    DWORD count = 0;
    if (!ReadFile(file.get(), head, sizeof(head), &count, nullptr))
        return ArchiveFormat::Unknown;
    if (count >= 4 && head[0] == 'P' && head[1] == 'K'
        && ((head[2] == 3 && head[3] == 4) || (head[2] == 5 && head[3] == 6)
            || (head[2] == 7 && head[3] == 8)))
        return ArchiveFormat::Zip;
    if (count >= 6 && std::memcmp(head, "7z\xBC\xAF\x27\x1C", 6) == 0)
        return ArchiveFormat::SevenZip;
    // RAR 1.5-4.x signature, then RAR 5.0+.
    if (count >= 7 && std::memcmp(head, "Rar!\x1A\x07\x00", 7) == 0)
        return ArchiveFormat::Rar;
    if (count >= 8 && std::memcmp(head, "Rar!\x1A\x07\x01\x00", 8) == 0)
        return ArchiveFormat::Rar;
    return ArchiveFormat::Unknown;
}

// ---------------------------------------------------------------- zip

size_t readZipBytes(void* opaque, mz_uint64 offset, void* buffer, size_t size)
{
    const HANDLE file = static_cast<HANDLE>(opaque);
    char* out = static_cast<char*>(buffer);
    std::size_t total = 0;
    while (total < size) {
        const mz_uint64 at = offset + total;
        OVERLAPPED position{};
        position.Offset = static_cast<DWORD>(at);
        position.OffsetHigh = static_cast<DWORD>(at >> 32);
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(size - total, 1u << 24));
        DWORD got = 0;
        if (!ReadFile(file, out + total, chunk, &got, &position) || got == 0)
            break;
        total += got;
    }
    return total;
}

struct ZipWriteState {
    FileHandle* file = nullptr;
    const std::atomic<bool>* cancel = nullptr;
    bool failed = false;
    bool cancelled = false;
};

bool isCancelled(const std::atomic<bool>* cancel) noexcept
{
    return cancel != nullptr && cancel->load(std::memory_order_acquire);
}

size_t writeZipBytes(void* opaque, mz_uint64, const void* buffer, size_t size)
{
    ZipWriteState* state = static_cast<ZipWriteState*>(opaque);
    if (isCancelled(state->cancel)) {
        state->cancelled = true;
        return 0;
    }
    if (!state->file->write(buffer, size)) {
        state->failed = true;
        return 0;
    }
    return size;
}

class ZipReader {
public:
    ZipReader() { mz_zip_zero_struct(&zip_); }
    ZipReader(const ZipReader&) = delete;
    ZipReader& operator=(const ZipReader&) = delete;
    ~ZipReader()
    {
        if (opened_)
            mz_zip_reader_end(&zip_);
    }

    std::string open(const std::wstring& path)
    {
        if (!file_.openForRead(path))
            return kOpenError;
        zip_.m_pRead = readZipBytes;
        zip_.m_pIO_opaque = file_.get();
        if (!mz_zip_reader_init(&zip_, file_.size(), 0))
            return std::string{"Not a valid ZIP archive ("}
                + mz_zip_get_error_string(mz_zip_get_last_error(&zip_)) + ")";
        opened_ = true;
        return {};
    }

    [[nodiscard]] std::size_t entryCount() { return mz_zip_reader_get_num_files(&zip_); }

    bool stat(std::size_t index, mz_zip_archive_file_stat& stat)
    {
        return mz_zip_reader_file_stat(&zip_, static_cast<mz_uint>(index), &stat) != 0;
    }

    std::string extractTo(std::size_t index, FileHandle& output, const std::atomic<bool>* cancel)
    {
        ZipWriteState state{&output, cancel, false, false};
        if (mz_zip_reader_extract_to_callback(&zip_, static_cast<mz_uint>(index), writeZipBytes,
                &state, 0))
            return {};
        if (state.cancelled)
            return kExtractCancelled;
        if (state.failed)
            return "Could not write the extracted file";
        return std::string{"ZIP data is damaged ("}
            + mz_zip_get_error_string(mz_zip_get_last_error(&zip_)) + ")";
    }

private:
    FileHandle file_;
    mz_zip_archive zip_;
    bool opened_ = false;
};

// Names without the UTF-8 flag are code page 437 in the ZIP specification, but
// many tools store UTF-8 anyway, so text that is valid UTF-8 is kept as it is.
std::string zipEntryName(const mz_zip_archive_file_stat& stat)
{
    const std::string name = stat.m_filename;
    std::wstring wide;
    if (codePageToWide(CP_UTF8, name, wide))
        return name;
    codePageToWide(437, name, wide);
    return wideToUtf8(wide.data(), wide.size());
}

ArchiveListing listZip(const std::wstring& file)
{
    ArchiveListing listing;
    listing.format = ArchiveFormat::Zip;
    ZipReader zip;
    listing.error = zip.open(file);
    if (!listing.error.empty())
        return listing;
    const std::size_t count = zip.entryCount();
    listing.entries.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        mz_zip_archive_file_stat stat;
        if (!zip.stat(i, stat)) {
            listing.error = "Could not read a ZIP directory entry";
            listing.entries.clear();
            return listing;
        }
        listing.entries.push_back({zipEntryName(stat), stat.m_uncomp_size, stat.m_is_directory != 0});
    }
    return listing;
}

std::string extractZip(const std::wstring& file, const std::vector<std::size_t>& indexes,
    OutputFiles& outputs, const std::atomic<bool>* cancel)
{
    ZipReader zip;
    if (std::string error = zip.open(file); !error.empty())
        return error;
    for (const std::size_t index : indexes) {
        if (isCancelled(cancel))
            return kExtractCancelled;
        mz_zip_archive_file_stat stat;
        if (index >= zip.entryCount() || !zip.stat(index, stat))
            return "Archive entry " + std::to_string(index) + " does not exist";
        const std::string path = zipEntryName(stat);
        if (stat.m_is_directory)
            return "Archive entry \"" + path + "\" is a directory";
        std::string baseName;
        if (const std::string reason = checkEntryName(path, baseName); !reason.empty())
            return describeBadName(path, reason);
        if (stat.m_is_encrypted)
            return passwordError();
        if (!stat.m_is_supported)
            return "Archive entry \"" + path + "\" uses an unsupported compression method";

        std::wstring partialPath;
        if (std::string error = outputs.add(index, baseName, partialPath); !error.empty())
            return error;
        FileHandle output;
        if (!output.openForWrite(partialPath))
            return "Could not create " + wideToUtf8(partialPath.c_str(), partialPath.size());
        if (std::string error = zip.extractTo(index, output, cancel); !error.empty())
            return error;
        if (!output.close())
            return "Could not write the extracted file";
    }
    return {};
}

// ---------------------------------------------------------------- 7z

constexpr std::size_t kSevenZipInputBuffer = 1u << 18;
constexpr UInt32 kSevenZipAesMethod = 0x06F10701;

void* allocSevenZip(ISzAllocPtr p, size_t size) { return SzAlloc(p, size); }
void freeSevenZip(ISzAllocPtr p, void* address) { SzFree(p, address); }
const ISzAlloc kSevenZipAlloc = {allocSevenZip, freeSevenZip};

class SevenZipReader {
public:
    SevenZipReader()
    {
        static std::once_flag crcTableReady;
        std::call_once(crcTableReady, [] { CrcGenerateTable(); });
        File_Construct(&input_.file);
        FileInStream_CreateVTable(&input_);
        LookToRead2_CreateVTable(&look_, 0);
        SzArEx_Init(&db_);
    }
    SevenZipReader(const SevenZipReader&) = delete;
    SevenZipReader& operator=(const SevenZipReader&) = delete;
    ~SevenZipReader()
    {
        ISzAlloc_Free(&kSevenZipAlloc, blockBuffer_);
        SzArEx_Free(&db_, &kSevenZipAlloc);
        if (look_.buf)
            ISzAlloc_Free(&kSevenZipAlloc, look_.buf);
        File_Close(&input_.file);
    }

    // Returns SZ_OK or the library error. kOpenFailed means the file could not be opened.
    SRes open(const std::wstring& path)
    {
        if (InFile_OpenW(&input_.file, path.c_str()) != 0)
            return kOpenFailed;
        look_.buf = static_cast<Byte*>(ISzAlloc_Alloc(&kSevenZipAlloc, kSevenZipInputBuffer));
        if (!look_.buf)
            return SZ_ERROR_MEM;
        look_.bufSize = kSevenZipInputBuffer;
        look_.realStream = &input_.vt;
        LookToRead2_INIT(&look_);
        return SzArEx_Open(&db_, &look_.vt, &kSevenZipAlloc, &kSevenZipAlloc);
    }

    [[nodiscard]] const CSzArEx& db() const noexcept { return db_; }

    [[nodiscard]] std::string entryName(std::size_t index) const
    {
        const size_t length = SzArEx_GetFileNameUtf16(&db_, index, nullptr);
        std::vector<UInt16> name(length);
        SzArEx_GetFileNameUtf16(&db_, index, name.data());
        return wideToUtf8(reinterpret_cast<const wchar_t*>(name.data()), length > 0 ? length - 1 : 0);
    }

    // True when the solid block holding this file is encrypted with 7zAES.
    [[nodiscard]] bool isEncrypted(std::size_t index) const
    {
        const UInt32 folder = db_.FileToFolder[index];
        if (folder == static_cast<UInt32>(-1))
            return false;
        const size_t begin = db_.db.FoCodersOffsets[folder];
        CSzData data;
        data.Data = db_.db.CodersData + begin;
        data.Size = db_.db.FoCodersOffsets[folder + 1] - begin;
        CSzFolder info;
        if (SzGetNextFolderItem(&info, &data) != SZ_OK)
            return false;
        for (UInt32 i = 0; i < info.NumCoders; ++i) {
            if (info.Coders[i].MethodID == kSevenZipAesMethod)
                return true;
        }
        return false;
    }

    // Unpacked size of the solid block that holds the file; 0 for an empty file, which has no block.
    [[nodiscard]] std::uint64_t blockUnpackSize(std::size_t index) const
    {
        const UInt32 folder = db_.FileToFolder[index];
        return folder == static_cast<UInt32>(-1) ? 0 : SzAr_GetFolderUnpackSize(&db_.db, folder);
    }

    // Unpacks the whole solid block that holds the file into one buffer that stays
    // allocated until the next file from another block or the destructor.
    SRes extract(std::size_t index, const Byte*& data, size_t& size)
    {
        size_t offset = 0;
        const SRes result = SzArEx_Extract(&db_, &look_.vt, static_cast<UInt32>(index), &blockIndex_,
            &blockBuffer_, &blockBufferSize_, &offset, &size, &kSevenZipAlloc, &kSevenZipAlloc);
        data = blockBuffer_ ? blockBuffer_ + offset : nullptr;
        return result;
    }

    static constexpr SRes kOpenFailed = -1;

private:
    CFileInStream input_{};
    CLookToRead2 look_{};
    CSzArEx db_{};
    UInt32 blockIndex_ = 0xFFFFFFFF;
    Byte* blockBuffer_ = nullptr;
    size_t blockBufferSize_ = 0;
};

// With encrypted headers SzArEx_Open fails with SZ_ERROR_UNSUPPORTED. The header
// is then an "encoded header" whose small plain-text description names the
// coder, so a 7zAES method id inside it means the archive needs a password.
bool sevenZipHeaderIsEncrypted(const std::wstring& path)
{
    FileHandle file;
    if (!file.openForRead(path))
        return false;
    unsigned char start[k7zStartHeaderSize];
    if (readZipBytes(file.get(), 0, start, sizeof(start)) != sizeof(start))
        return false;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::memcpy(&offset, start + 12, 8);
    std::memcpy(&size, start + 20, 8);
    if (size == 0 || size > 4096)
        return false;
    std::vector<unsigned char> header(static_cast<std::size_t>(size));
    if (readZipBytes(file.get(), k7zStartHeaderSize + offset, header.data(), header.size())
        != header.size())
        return false;
    constexpr unsigned char kEncodedHeader = 0x17;
    constexpr unsigned char aes[] = {0x06, 0xF1, 0x07, 0x01};
    return header[0] == kEncodedHeader
        && std::search(header.begin(), header.end(), std::begin(aes), std::end(aes)) != header.end();
}

std::string sevenZipError(SRes result, const std::wstring& path)
{
    switch (result) {
    case SevenZipReader::kOpenFailed:
        return kOpenError;
    case SZ_ERROR_MEM:
        return "Not enough memory to unpack the 7z archive";
    case SZ_ERROR_UNSUPPORTED:
        if (sevenZipHeaderIsEncrypted(path))
            return passwordError();
        return "The 7z archive uses an unsupported compression method";
    case SZ_ERROR_CRC:
        return "7z data is damaged (CRC mismatch)";
    case SZ_ERROR_INPUT_EOF:
        return "The 7z archive is incomplete";
    case SZ_ERROR_NO_ARCHIVE:
    case SZ_ERROR_ARCHIVE:
        return "Not a valid 7z archive";
    default:
        return "7z error " + std::to_string(result);
    }
}

ArchiveListing listSevenZip(const std::wstring& file)
{
    ArchiveListing listing;
    listing.format = ArchiveFormat::SevenZip;
    SevenZipReader archive;
    if (const SRes result = archive.open(file); result != SZ_OK) {
        listing.error = sevenZipError(result, file);
        return listing;
    }
    const CSzArEx& db = archive.db();
    listing.entries.reserve(db.NumFiles);
    for (UInt32 i = 0; i < db.NumFiles; ++i)
        listing.entries.push_back({archive.entryName(i), SzArEx_GetFileSize(&db, i), SzArEx_IsDir(&db, i) != 0});
    return listing;
}

std::uint64_t availablePhysicalMemory()
{
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    // When the query fails the 1 GiB cap alone applies.
    return GlobalMemoryStatusEx(&status) != 0 ? status.ullAvailPhys : UINT64_MAX;
}

std::string megabytes(std::uint64_t bytes)
{
    return std::to_string((bytes + (1u << 20) - 1) >> 20) + " MB";
}

std::string extractSevenZip(const std::wstring& file, const std::vector<std::size_t>& indexes,
    OutputFiles& outputs, const std::atomic<bool>* cancel)
{
    SevenZipReader archive;
    if (const SRes result = archive.open(file); result != SZ_OK)
        return sevenZipError(result, file);

    struct Job {
        std::size_t index;
        std::wstring partialPath;
    };
    std::vector<Job> jobs;
    for (const std::size_t index : indexes) {
        if (index >= archive.db().NumFiles)
            return "Archive entry " + std::to_string(index) + " does not exist";
        const std::string path = archive.entryName(index);
        if (SzArEx_IsDir(&archive.db(), index))
            return "Archive entry \"" + path + "\" is a directory";
        std::string baseName;
        if (const std::string reason = checkEntryName(path, baseName); !reason.empty())
            return describeBadName(path, reason);
        if (archive.isEncrypted(index))
            return passwordError();
        Job job{index, {}};
        if (std::string error = outputs.add(index, baseName, job.partialPath); !error.empty())
            return error;
        jobs.push_back(std::move(job));
    }

    // SzArEx_Extract unpacks a whole solid block into one buffer, so a block larger than the limit is
    // refused before any memory is allocated.
    const std::uint64_t limit = sevenZipUnpackLimit(availablePhysicalMemory());
    for (const Job& job : jobs) {
        if (const std::uint64_t block = archive.blockUnpackSize(job.index); block > limit) {
            return "The 7z archive has a solid block of " + megabytes(block) + " that must be unpacked in memory, "
                "more than the " + megabytes(limit) + " allowed; install it manually";
        }
    }

    // Files of one solid block are unpacked once when they are requested in
    // archive order.
    std::sort(jobs.begin(), jobs.end(),
        [](const Job& a, const Job& b) { return a.index < b.index; });
    for (const Job& job : jobs) {
        if (isCancelled(cancel))
            return kExtractCancelled;
        const Byte* data = nullptr;
        size_t size = 0;
        if (const SRes result = archive.extract(job.index, data, size); result != SZ_OK)
            return sevenZipError(result, file);
        FileHandle output;
        if (!output.openForWrite(job.partialPath))
            return "Could not create " + wideToUtf8(job.partialPath.c_str(), job.partialPath.size());
        if (!output.write(data, size) || !output.close())
            return "Could not write the extracted file";
    }
    return {};
}

// ---------------------------------------------------------------- rar

std::string rarError(int code)
{
    switch (code) {
    case ERAR_MISSING_PASSWORD:
    case ERAR_BAD_PASSWORD:
        return passwordError();
    case ERAR_NO_MEMORY:
        return "Not enough memory to unpack the RAR archive";
    case ERAR_BAD_DATA:
        return "RAR data is damaged (checksum mismatch)";
    case ERAR_BAD_ARCHIVE:
    case ERAR_UNKNOWN_FORMAT:
        return "Not a valid RAR archive";
    case ERAR_EOPEN:
        return kOpenError;
    case ERAR_ECREATE:
    case ERAR_EWRITE:
        return "Could not write the extracted file";
    case ERAR_EREAD:
        return "Could not read the RAR archive";
    case ERAR_LARGE_DICT:
        return "The RAR archive needs a dictionary that is too large";
    default:
        return "RAR error " + std::to_string(code);
    }
}

struct RarCancelState {
    const std::atomic<bool>* cancel = nullptr;
    bool cancelled = false;
};

// UnRAR calls this for every block of extracted data; -1 stops the extraction. The other messages
// (volume changes, passwords) keep their behavior without a callback, which is returning 0.
int CALLBACK rarCallback(UINT message, LPARAM userData, LPARAM, LPARAM)
{
    if (message != UCM_PROCESSDATA)
        return 0;
    RarCancelState* state = reinterpret_cast<RarCancelState*>(userData);
    if (!isCancelled(state->cancel))
        return 0;
    state->cancelled = true;
    return -1;
}

class RarReader {
public:
    RarReader() = default;
    RarReader(const RarReader&) = delete;
    RarReader& operator=(const RarReader&) = delete;
    ~RarReader()
    {
        if (handle_)
            RARCloseArchive(handle_);
    }

    std::string open(const std::wstring& path, unsigned mode)
    {
        std::wstring name = path;
        RAROpenArchiveDataEx data{};
        data.ArcNameW = name.data();
        data.OpenMode = mode;
        handle_ = RAROpenArchiveEx(&data);
        if (!handle_)
            return rarError(static_cast<int>(data.OpenResult));
        if (data.OpenResult != ERAR_SUCCESS)
            return rarError(static_cast<int>(data.OpenResult));
        if (data.Flags & ROADF_VOLUME)
            return "Multi-volume RAR archives are not supported";
        return {};
    }

    int readHeader(RARHeaderDataEx& header) { return RARReadHeaderEx(handle_, &header); }

    int skip() { return RARProcessFileW(handle_, RAR_SKIP, nullptr, nullptr); }

    // Installs the callback only when there is a flag to watch, so a call without one keeps UnRAR's
    // default handling of every message.
    void watch(const std::atomic<bool>* cancel)
    {
        if (cancel == nullptr || !handle_)
            return;
        cancelState_.cancel = cancel;
        RARSetCallback(handle_, rarCallback, reinterpret_cast<LPARAM>(&cancelState_));
    }

    [[nodiscard]] bool wasCancelled() const noexcept { return cancelState_.cancelled; }

    int extractTo(std::wstring& path)
    {
        return RARProcessFileW(handle_, RAR_EXTRACT, nullptr, path.data());
    }

private:
    HANDLE handle_ = nullptr;
    RarCancelState cancelState_;
};

struct RarEntry {
    std::string path;
    std::uint64_t size = 0;
    bool isDirectory = false;
    bool isEncrypted = false;
};

// Symbolic links and hard links (RedirType != 0) are not entries.
bool readRarEntry(const RARHeaderDataEx& header, RarEntry& entry)
{
    if (header.RedirType != 0)
        return false;
    std::wstring name{header.FileNameW};
    std::replace(name.begin(), name.end(), L'\\', L'/');
    entry.path = wideToUtf8(name.data(), name.size());
    entry.size = (static_cast<std::uint64_t>(header.UnpSizeHigh) << 32) | header.UnpSize;
    entry.isDirectory = (header.Flags & RHDF_DIRECTORY) != 0;
    entry.isEncrypted = (header.Flags & RHDF_ENCRYPTED) != 0;
    return true;
}

ArchiveListing listRar(const std::wstring& file)
{
    ArchiveListing listing;
    listing.format = ArchiveFormat::Rar;
    RarReader archive;
    listing.error = archive.open(file, RAR_OM_LIST);
    if (!listing.error.empty())
        return listing;
    // The header is about 12 KB, too large for the stack of a worker thread.
    const auto header = std::make_unique<RARHeaderDataEx>();
    for (;;) {
        const int code = archive.readHeader(*header);
        if (code == ERAR_END_ARCHIVE)
            break;
        if (code != ERAR_SUCCESS) {
            listing.error = rarError(code);
            listing.entries.clear();
            return listing;
        }
        RarEntry entry;
        if (readRarEntry(*header, entry))
            listing.entries.push_back({entry.path, entry.size, entry.isDirectory});
        if (const int skipCode = archive.skip(); skipCode != ERAR_SUCCESS) {
            listing.error = rarError(skipCode);
            listing.entries.clear();
            return listing;
        }
    }
    return listing;
}

std::string extractRar(const std::wstring& file, const std::vector<std::size_t>& indexes,
    OutputFiles& outputs, const std::atomic<bool>* cancel)
{
    RarReader archive;
    if (std::string error = archive.open(file, RAR_OM_EXTRACT); !error.empty())
        return error;
    archive.watch(cancel);
    const std::set<std::size_t> wanted(indexes.begin(), indexes.end());
    std::size_t remaining = wanted.size();
    std::size_t entryIndex = 0;
    const auto header = std::make_unique<RARHeaderDataEx>();
    while (remaining > 0) {
        if (isCancelled(cancel))
            return kExtractCancelled;
        const int code = archive.readHeader(*header);
        if (code == ERAR_END_ARCHIVE)
            break;
        if (code != ERAR_SUCCESS)
            return rarError(code);
        RarEntry entry;
        if (!readRarEntry(*header, entry)) {
            if (const int skipCode = archive.skip(); skipCode != ERAR_SUCCESS)
                return rarError(skipCode);
            continue;
        }
        const std::size_t thisIndex = entryIndex++;
        // Solid archives are still unpacked by skip() so later files can be read.
        if (!wanted.contains(thisIndex)) {
            if (const int skipCode = archive.skip(); skipCode != ERAR_SUCCESS)
                return rarError(skipCode);
            continue;
        }
        --remaining;
        if (entry.isDirectory)
            return "Archive entry \"" + entry.path + "\" is a directory";
        std::string baseName;
        if (const std::string reason = checkEntryName(entry.path, baseName); !reason.empty())
            return describeBadName(entry.path, reason);
        if (entry.isEncrypted)
            return passwordError();
        std::wstring partialPath;
        if (std::string error = outputs.add(thisIndex, baseName, partialPath); !error.empty())
            return error;
        if (const int extractCode = archive.extractTo(partialPath); extractCode != ERAR_SUCCESS)
            return archive.wasCancelled() ? std::string{kExtractCancelled} : rarError(extractCode);
    }
    if (remaining > 0)
        return "Archive entry " + std::to_string(*wanted.rbegin()) + " does not exist";
    return {};
}

}  // namespace

ArchiveFormat detectArchiveFormat(const std::wstring& file)
{
    FileHandle handle;
    if (!handle.openForRead(file))
        return ArchiveFormat::Unknown;
    return detectFormat(handle);
}

ArchiveListing listArchive(const std::wstring& file)
{
    switch (detectArchiveFormat(file)) {
    case ArchiveFormat::Zip:
        return listZip(file);
    case ArchiveFormat::SevenZip:
        return listSevenZip(file);
    case ArchiveFormat::Rar:
        return listRar(file);
    case ArchiveFormat::Unknown:
        break;
    }
    ArchiveListing listing;
    FileHandle handle;
    listing.error = handle.openForRead(file) ? notAnArchiveError() : std::string{kOpenError};
    return listing;
}

std::string extractArchiveFiles(const std::wstring& file, const std::vector<std::size_t>& indexes,
    const std::wstring& outDir, std::vector<std::wstring>& written, const std::atomic<bool>* cancel)
{
    written.clear();
    const std::set<std::size_t> distinct(indexes.begin(), indexes.end());
    if (distinct.size() != indexes.size())
        return "The same archive entry was requested twice";

    OutputFiles outputs{outDir};
    std::string error;
    switch (detectArchiveFormat(file)) {
    case ArchiveFormat::Zip:
        error = extractZip(file, indexes, outputs, cancel);
        break;
    case ArchiveFormat::SevenZip:
        error = extractSevenZip(file, indexes, outputs, cancel);
        break;
    case ArchiveFormat::Rar:
        error = extractRar(file, indexes, outputs, cancel);
        break;
    case ArchiveFormat::Unknown:
        return notAnArchiveError();
    }
    if (!error.empty())
        return error;
    return outputs.commit(written);
}

std::uint64_t sevenZipUnpackLimit(std::uint64_t availablePhysicalBytes) noexcept
{
    constexpr std::uint64_t kMaxBlockBytes = 1ull << 30;
    return std::min(kMaxBlockBytes, availablePhysicalBytes / 2);
}

Ba2Plan planBa2Install(const ArchiveListing& listing)
{
    Ba2Plan plan;
    std::set<std::string> lowerNames;
    for (std::size_t i = 0; i < listing.entries.size(); ++i) {
        const ArchiveEntry& entry = listing.entries[i];
        if (entry.isDirectory || isAppleDoubleJunk(entry.path))
            continue;
        if (!endsWithNoCase(entry.path, ".ba2")) {
            plan.skipped.push_back(entry.path);
            continue;
        }
        std::string baseName;
        std::string problem = checkEntryName(entry.path, baseName);
        if (problem.empty() && baseName.size() == 4)
            problem = "the file name has no text before \".ba2\"";
        if (problem.empty() && startsWithNoCase(baseName, "SeventySix"))
            problem = "SeventySix archives belong to the game";
        if (!problem.empty()) {
            plan.error = describeBadName(entry.path, problem);
        } else if (!lowerNames.insert(lowerAscii(baseName)).second) {
            plan.error = "The archive holds more than one .ba2 file named \"" + baseName + "\"";
        } else {
            plan.ba2Indexes.push_back(i);
            plan.ba2Names.push_back(baseName);
        }
        if (!plan.error.empty()) {
            plan.ba2Indexes.clear();
            plan.ba2Names.clear();
            return plan;
        }
    }
    return plan;
}

}  // namespace fallout76::modBrowser
