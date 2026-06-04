#pragma once

#if defined(__GNUC__) && __GNUC__ < 8
#include <direct.h>
#include <sys/stat.h>
#include <windows.h>

#include <algorithm>
#include <ctime>
#include <string>
#include <vector>

namespace minigit_fs {

class path {
public:
    path() = default;
    path(const char* value) : value_(normalize(value)) {}
    path(const std::string& value) : value_(normalize(value)) {}

    std::string string() const { return value_; }
    std::string generic_string() const {
        std::string out = value_;
        std::replace(out.begin(), out.end(), '\\', '/');
        return out;
    }
    bool is_relative() const {
        return value_.size() < 2 || value_[1] != ':';
    }
    path parent_path() const {
        const auto pos = value_.find_last_of("\\/");
        if (pos == std::string::npos) return path();
        return path(value_.substr(0, pos));
    }
    bool empty() const { return value_.empty(); }

    path operator/(const path& other) const {
        if (value_.empty()) return other;
        if (!other.is_relative()) return other;
        if (value_.back() == '\\' || value_.back() == '/') return path(value_ + other.value_);
        return path(value_ + "\\" + other.value_);
    }

    bool operator<(const path& other) const { return generic_string() < other.generic_string(); }
    bool operator==(const path& other) const { return generic_string() == other.generic_string(); }

private:
    std::string value_;

    static std::string normalize(std::string value) {
        std::replace(value.begin(), value.end(), '/', '\\');
        while (value.size() > 1 && (value.back() == '\\' || value.back() == '/')) value.pop_back();
        return value;
    }
};

inline bool exists(const path& p) {
    return GetFileAttributesA(p.string().c_str()) != INVALID_FILE_ATTRIBUTES;
}

inline bool is_regular_file(const path& p) {
    const DWORD attrs = GetFileAttributesA(p.string().c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

inline bool is_directory(const path& p) {
    const DWORD attrs = GetFileAttributesA(p.string().c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY);
}

inline void create_directories(const path& p) {
    if (p.empty() || exists(p)) return;
    create_directories(p.parent_path());
    _mkdir(p.string().c_str());
}

inline path current_path() {
    char buffer[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, buffer);
    return path(buffer);
}

inline path weakly_canonical(const path& p) {
    char buffer[MAX_PATH];
    const DWORD length = GetFullPathNameA(p.string().c_str(), MAX_PATH, buffer, nullptr);
    if (length == 0 || length >= MAX_PATH) return p;
    return path(buffer);
}

inline path relative(const path& target, const path& base) {
    std::string t = weakly_canonical(target).generic_string();
    std::string b = weakly_canonical(base).generic_string();
    std::string tl = t;
    std::string bl = b;
    std::transform(tl.begin(), tl.end(), tl.begin(), ::tolower);
    std::transform(bl.begin(), bl.end(), bl.begin(), ::tolower);
    if (tl.find(bl) == 0) {
        std::string out = t.substr(b.size());
        while (!out.empty() && (out.front() == '/' || out.front() == '\\')) out.erase(out.begin());
        return path(out);
    }
    return path(t);
}

using file_time_type = std::time_t;

inline file_time_type last_write_time(const path& p) {
    struct stat info {};
    if (stat(p.string().c_str(), &info) != 0) return 0;
    return info.st_mtime;
}

class directory_entry {
public:
    explicit directory_entry(path p) : path_(std::move(p)) {}
    bool is_regular_file() const { return minigit_fs::is_regular_file(path_); }
    path path() const { return path_; }

private:
    minigit_fs::path path_;
};

class recursive_directory_iterator {
public:
    explicit recursive_directory_iterator(const path& root) { collect(root); }
    std::vector<directory_entry>::const_iterator begin() const { return entries_.begin(); }
    std::vector<directory_entry>::const_iterator end() const { return entries_.end(); }

private:
    std::vector<directory_entry> entries_;

    void collect(const path& dir) {
        WIN32_FIND_DATAA data;
        const std::string pattern = (dir / path("*")).string();
        HANDLE handle = FindFirstFileA(pattern.c_str(), &data);
        if (handle == INVALID_HANDLE_VALUE) return;
        do {
            const std::string name = data.cFileName;
            if (name == "." || name == "..") continue;
            path child = dir / path(name);
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) collect(child);
            else entries_.emplace_back(child);
        } while (FindNextFileA(handle, &data));
        FindClose(handle);
    }
};

} // namespace minigit_fs
#else
#include <filesystem>
namespace minigit_fs = std::filesystem;
#endif
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace minigit {

struct CommandResult {
    int code = 0;
    std::string message;

    CommandResult() = default;
    CommandResult(int resultCode, std::string resultMessage)
        : code(resultCode), message(std::move(resultMessage)) {}
};

struct Commit {
    std::string id;
    std::string parent;
    std::string message;
    std::string timestamp;
    std::string branch;
    std::map<std::string, std::string> files;
};

class MiniGit {
public:
    explicit MiniGit(minigit_fs::path root);
    CommandResult run(const std::vector<std::string>& args);

private:
    minigit_fs::path root_;
    minigit_fs::path repo_;

    CommandResult init();
    CommandResult add(const std::string& file);
    CommandResult commit(const std::string& message);
    CommandResult status();
    CommandResult log();
    CommandResult diff(const std::string& file);
    CommandResult checkoutFile(const std::string& commitId, const std::string& file);
    CommandResult branch(const std::string& name);
    CommandResult checkoutBranch(const std::string& name);
    CommandResult merge(const std::string& branchName);
    CommandResult recent();
    CommandResult help() const;

    bool isRepo() const;
    std::string currentBranch() const;
    std::string headCommitId() const;
    void setBranchHead(const std::string& branch, const std::string& commitId) const;

    std::map<std::string, std::string> readIndex() const;
    void writeIndex(const std::map<std::string, std::string>& index) const;
    void clearIndex() const;

    Commit readCommit(const std::string& id) const;
    void writeCommit(const Commit& commitData) const;
    std::map<std::string, std::string> readHeadFiles() const;

    std::string storeBlob(const std::string& content) const;
    std::string readBlob(const std::string& hash) const;
    static std::string hashContent(const std::string& content);
    static std::string nowIso();

    std::vector<minigit_fs::path> workingFiles() const;
    std::set<std::string> trackedAndStagedFiles() const;
    bool isIgnoredPath(const minigit_fs::path& path) const;
    minigit_fs::path normalizeUserPath(const std::string& file) const;

    std::string commonAncestor(std::string left, std::string right) const;
    void restoreSnapshot(const std::map<std::string, std::string>& files) const;
    static std::vector<std::string> splitLines(const std::string& text);
};

} // namespace minigit
