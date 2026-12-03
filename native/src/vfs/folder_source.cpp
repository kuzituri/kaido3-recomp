#include "vfs/folder_source.h"

#include <algorithm>
#include <fstream>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace {

bool is_sep(char c) { return c == '/' || c == '\\'; }

std::string upper_ascii(std::string s) {
    for (char& c : s) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    }
    return s;
}

}  // namespace

bool FolderSource::resolve(const std::string& path, fs::path& out) const {
    fs::path cur = root_;
    size_t i = 0;
    while (i <= path.size()) {
        size_t j = i;
        while (j < path.size() && !is_sep(path[j])) ++j;
        std::string comp = path.substr(i, j - i);
        i = j + 1;
        if (comp.empty() || comp == ".") continue;
        if (comp == "..") return false;

        std::error_code ec;
        fs::path direct = cur / comp;
        if (fs::exists(direct, ec)) {
            cur = direct;
            continue;
        }
        // Not found as spelled: look for a case-insensitive match among the entries.
        fs::directory_iterator it(cur, ec);
        if (ec) return false;
        bool found = false;
        const std::string want = upper_ascii(comp);
        for (; it != fs::directory_iterator(); it.increment(ec)) {
            if (ec) return false;
            if (upper_ascii(it->path().filename().string()) == want) {
                cur = it->path();
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    out = cur;
    return true;
}

bool FolderSource::exists(const std::string& path) const {
    fs::path p;
    std::error_code ec;
    return resolve(path, p) && fs::is_regular_file(p, ec);
}

bool FolderSource::size(const std::string& path, uint64_t& out) const {
    fs::path p;
    std::error_code ec;
    if (!resolve(path, p) || !fs::is_regular_file(p, ec)) return false;
    auto s = fs::file_size(p, ec);
    if (ec) return false;
    out = static_cast<uint64_t>(s);
    return true;
}

bool FolderSource::read(const std::string& path, uint64_t offset, void* dst, uint64_t len) const {
    fs::path p;
    uint64_t total = 0;
    if (!size(path, total)) return false;
    if (offset > total || len > total - offset) return false;
    if (!resolve(path, p)) return false;

    std::ifstream in(p, std::ios::binary);
    if (!in) return false;
    in.seekg(static_cast<std::streamoff>(offset));
    if (!in) return false;

    // Read in chunks: len may exceed what one stream call takes.
    auto* out = static_cast<char*>(dst);
    constexpr uint64_t kChunk = 64ull << 20;
    uint64_t done = 0;
    while (done < len) {
        uint64_t n = std::min<uint64_t>(kChunk, len - done);
        in.read(out + done, static_cast<std::streamsize>(n));
        if (static_cast<uint64_t>(in.gcount()) != n) return false;
        done += n;
    }
    return true;
}
