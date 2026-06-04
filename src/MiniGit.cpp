#include "MiniGit.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <queue>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace fs = minigit_fs;

namespace minigit {
namespace {

std::string readText(const fs::path& path) {
    std::ifstream in(path.string(), std::ios::binary);
    if (!in) {
        throw std::runtime_error("Unable to read " + path.string());
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

void writeText(const fs::path& path, const std::string& text) {
    if (!path.parent_path().empty()) {
        fs::create_directories(path.parent_path());
    }
    std::ofstream out(path.string(), std::ios::binary);
    if (!out) {
        throw std::runtime_error("Unable to write " + path.string());
    }
    out << text;
}

std::string trimCr(std::string value) {
    while (!value.empty() && (value.back() == '\r' || value.back() == '\n')) {
        value.pop_back();
    }
    return value;
}

std::string escapeField(const std::string& value) {
    std::string out;
    for (char ch : value) {
        if (ch == '\\') out += "\\\\";
        else if (ch == '\n') out += "\\n";
        else if (ch == '\t') out += "\\t";
        else out += ch;
    }
    return out;
}

std::string unescapeField(const std::string& value) {
    std::string out;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\' && i + 1 < value.size()) {
            const char next = value[++i];
            if (next == 'n') out += '\n';
            else if (next == 't') out += '\t';
            else out += next;
        } else {
            out += value[i];
        }
    }
    return out;
}

std::vector<std::string> splitTab(const std::string& line) {
    std::vector<std::string> parts;
    std::string part;
    std::stringstream ss(line);
    while (std::getline(ss, part, '\t')) {
        parts.push_back(part);
    }
    return parts;
}

} // namespace

MiniGit::MiniGit(fs::path root) : root_(std::move(root)), repo_(root_ / ".minigit") {}

CommandResult MiniGit::run(const std::vector<std::string>& args) {
    try {
        if (args.empty() || args[0] == "help") return help();
        const std::string& command = args[0];

        if (command == "init") return init();
        if (!isRepo()) return {1, "Not a MiniGit repository. Run `minigit init` first."};

        if (command == "add") {
            if (args.size() != 2) return {1, "Usage: minigit add <file>"};
            return add(args[1]);
        }
        if (command == "commit") {
            if (args.size() < 3 || args[1] != "-m") return {1, "Usage: minigit commit -m \"message\""};
            std::string message;
            for (std::size_t i = 2; i < args.size(); ++i) {
                if (i > 2) message += " ";
                message += args[i];
            }
            return commit(message);
        }
        if (command == "status") return status();
        if (command == "log") return log();
        if (command == "diff") {
            if (args.size() != 2) return {1, "Usage: minigit diff <file>"};
            return diff(args[1]);
        }
        if (command == "checkout") {
            if (args.size() != 3) return {1, "Usage: minigit checkout <commit-id> <file>"};
            return checkoutFile(args[1], args[2]);
        }
        if (command == "branch") {
            if (args.size() != 2) return {1, "Usage: minigit branch <name>"};
            return branch(args[1]);
        }
        if (command == "checkout-branch") {
            if (args.size() != 2) return {1, "Usage: minigit checkout-branch <name>"};
            return checkoutBranch(args[1]);
        }
        if (command == "merge") {
            if (args.size() != 2) return {1, "Usage: minigit merge <branch>"};
            return merge(args[1]);
        }
        if (command == "recent") return recent();

        return {1, "Unknown command `" + command + "`. Run `minigit help`."};
    } catch (const std::exception& ex) {
        return {1, std::string("Error: ") + ex.what()};
    }
}

CommandResult MiniGit::init() {
    if (isRepo()) {
        return {0, "MiniGit repository already initialized."};
    }
    fs::create_directories(repo_ / "objects");
    fs::create_directories(repo_ / "commits");
    fs::create_directories(repo_ / "refs");
    writeText(repo_ / "HEAD", "main\n");
    writeText(repo_ / "refs" / "main", "\n");
    writeText(repo_ / "index", "");
    return {0, "Initialized empty MiniGit repository in " + repo_.string()};
}

CommandResult MiniGit::add(const std::string& file) {
    const fs::path path = normalizeUserPath(file);
    if (!fs::exists(path) || !fs::is_regular_file(path)) {
        return {1, "File not found: " + file};
    }
    if (isIgnoredPath(path)) {
        return {1, "Refusing to track MiniGit/Git/build metadata: " + file};
    }

    const std::string relative = fs::relative(path, root_).generic_string();
    const std::string hash = storeBlob(readText(path));
    auto index = readIndex();
    index[relative] = hash;
    writeIndex(index);

    return {0, "Staged " + relative + " (" + hash.substr(0, 12) + ")"};
}

CommandResult MiniGit::commit(const std::string& message) {
    const auto index = readIndex();
    if (index.empty()) {
        return {1, "Nothing staged. Use `minigit add <file>` first."};
    }

    Commit next;
    next.parent = headCommitId();
    next.message = message;
    next.timestamp = nowIso();
    next.branch = currentBranch();
    next.files = readHeadFiles();
    for (const auto& entry : index) {
        next.files[entry.first] = entry.second;
    }

    std::ostringstream idMaterial;
    idMaterial << next.parent << '\n' << next.message << '\n' << next.timestamp << '\n' << next.branch << '\n';
    for (const auto& entry : next.files) idMaterial << entry.first << '\t' << entry.second << '\n';
    next.id = hashContent(idMaterial.str());

    writeCommit(next);
    setBranchHead(next.branch, next.id);
    clearIndex();

    return {0, "Committed " + next.id.substr(0, 12) + " on " + next.branch + ": " + message};
}

CommandResult MiniGit::status() {
    const auto tracked = readHeadFiles();
    const auto index = readIndex();
    std::ostringstream out;
    out << "On branch " << currentBranch() << "\n";
    out << "HEAD " << (headCommitId().empty() ? "(no commits)" : headCommitId().substr(0, 12)) << "\n\n";

    out << "Staged files:\n";
    if (index.empty()) out << "  (none)\n";
    for (const auto& entry : index) out << "  " << entry.first << " -> " << entry.second.substr(0, 12) << "\n";

    out << "\nModified tracked files:\n";
    bool anyModified = false;
    for (const auto& entry : tracked) {
        const std::string& path = entry.first;
        const std::string& oldHash = entry.second;
        const fs::path full = root_ / fs::path(path);
        if (!fs::exists(full)) {
            out << "  deleted: " << path << "\n";
            anyModified = true;
            continue;
        }
        const std::string currentHash = hashContent(readText(full));
        if (currentHash != oldHash && index.find(path) == index.end()) {
            out << "  modified: " << path << "\n";
            anyModified = true;
        }
    }
    if (!anyModified) out << "  (none)\n";

    const auto known = trackedAndStagedFiles();
    out << "\nUntracked files:\n";
    bool anyUntracked = false;
    for (const auto& path : workingFiles()) {
        const std::string relative = fs::relative(path, root_).generic_string();
        if (known.find(relative) == known.end()) {
            out << "  " << relative << "\n";
            anyUntracked = true;
        }
    }
    if (!anyUntracked) out << "  (none)\n";

    return {0, out.str()};
}

CommandResult MiniGit::log() {
    std::ostringstream out;
    std::string id = headCommitId();
    if (id.empty()) return {0, "No commits yet."};

    while (!id.empty()) {
        const Commit commitData = readCommit(id);
        out << "commit " << commitData.id << "\n";
        out << "Branch: " << commitData.branch << "\n";
        out << "Date:   " << commitData.timestamp << "\n";
        out << "Parent: " << (commitData.parent.empty() ? "(root)" : commitData.parent.substr(0, 12)) << "\n";
        out << "\n    " << commitData.message << "\n\n";
        id = commitData.parent;
    }
    return {0, out.str()};
}

CommandResult MiniGit::diff(const std::string& file) {
    const fs::path path = normalizeUserPath(file);
    const std::string relative = fs::relative(path, root_).generic_string();
    const auto tracked = readHeadFiles();
    const auto it = tracked.find(relative);
    if (it == tracked.end()) return {1, "File is not tracked in HEAD: " + relative};
    if (!fs::exists(path)) return {1, "Working file does not exist: " + relative};

    const auto oldLines = splitLines(readBlob(it->second));
    const auto newLines = splitLines(readText(path));
    const std::size_t n = oldLines.size();
    const std::size_t m = newLines.size();
    std::vector<std::vector<int>> dp(n + 1, std::vector<int>(m + 1, 0));
    for (std::size_t i = n; i-- > 0;) {
        for (std::size_t j = m; j-- > 0;) {
            if (oldLines[i] == newLines[j]) dp[i][j] = dp[i + 1][j + 1] + 1;
            else dp[i][j] = std::max(dp[i + 1][j], dp[i][j + 1]);
        }
    }

    std::ostringstream out;
    out << "diff -- " << relative << "\n";
    std::size_t i = 0;
    std::size_t j = 0;
    bool changed = false;
    while (i < n || j < m) {
        if (i < n && j < m && oldLines[i] == newLines[j]) {
            out << "  " << oldLines[i++] << "\n";
            ++j;
        } else if (j < m && (i == n || dp[i][j + 1] >= dp[i + 1][j])) {
            out << "+ " << newLines[j++] << "\n";
            changed = true;
        } else if (i < n) {
            out << "- " << oldLines[i++] << "\n";
            changed = true;
        }
    }

    if (!changed) return {0, "No changes in " + relative};
    return {0, out.str()};
}

CommandResult MiniGit::checkoutFile(const std::string& commitId, const std::string& file) {
    const Commit commitData = readCommit(commitId);
    const fs::path path = normalizeUserPath(file);
    const std::string relative = fs::relative(path, root_).generic_string();
    const auto it = commitData.files.find(relative);
    if (it == commitData.files.end()) {
        return {1, "File " + relative + " does not exist in commit " + commitId.substr(0, 12)};
    }
    writeText(path, readBlob(it->second));
    return {0, "Restored " + relative + " from " + commitId.substr(0, 12)};
}

CommandResult MiniGit::branch(const std::string& name) {
    if (name.empty() || name.find('/') != std::string::npos || name.find('\\') != std::string::npos) {
        return {1, "Branch name must be non-empty and cannot contain slashes."};
    }
    const fs::path ref = repo_ / "refs" / name;
    if (fs::exists(ref)) return {1, "Branch already exists: " + name};
    writeText(ref, headCommitId() + "\n");
    return {0, "Created branch " + name + " at " + (headCommitId().empty() ? "(no commits)" : headCommitId().substr(0, 12))};
}

CommandResult MiniGit::checkoutBranch(const std::string& name) {
    const fs::path ref = repo_ / "refs" / name;
    if (!fs::exists(ref)) return {1, "Branch does not exist: " + name};
    writeText(repo_ / "HEAD", name + "\n");
    const std::string id = trimCr(readText(ref));
    if (!id.empty() && id != "\n") {
        restoreSnapshot(readCommit(id).files);
    }
    clearIndex();
    return {0, "Switched to branch " + name};
}

CommandResult MiniGit::merge(const std::string& branchName) {
    const std::string current = currentBranch();
    if (branchName == current) return {1, "Cannot merge a branch into itself."};
    const fs::path ref = repo_ / "refs" / branchName;
    if (!fs::exists(ref)) return {1, "Branch does not exist: " + branchName};

    const std::string currentHead = headCommitId();
    const std::string otherHead = trimCr(readText(ref));
    if (otherHead.empty()) return {1, "Branch has no commits: " + branchName};
    if (currentHead.empty()) return {1, "Current branch has no commits. Checkout the other branch instead."};

    const std::string baseId = commonAncestor(currentHead, otherHead);
    if (baseId.empty()) return {1, "No common ancestor found."};

    const auto base = readCommit(baseId).files;
    const auto ours = readCommit(currentHead).files;
    const auto theirs = readCommit(otherHead).files;

    std::set<std::string> allPaths;
    for (const auto& entry : base) allPaths.insert(entry.first);
    for (const auto& entry : ours) allPaths.insert(entry.first);
    for (const auto& entry : theirs) allPaths.insert(entry.first);

    std::map<std::string, std::string> merged = ours;
    std::vector<std::string> changed;
    std::vector<std::string> conflicts;

    for (const auto& path : allPaths) {
        const std::string baseHash = base.count(path) ? base.at(path) : "";
        const std::string ourHash = ours.count(path) ? ours.at(path) : "";
        const std::string theirHash = theirs.count(path) ? theirs.at(path) : "";

        if (theirHash == ourHash) continue;
        if (ourHash == baseHash) {
            if (theirHash.empty()) merged.erase(path);
            else merged[path] = theirHash;
            changed.push_back(path);
        } else if (theirHash != baseHash) {
            conflicts.push_back(path);
        }
    }

    if (!conflicts.empty()) {
        std::ostringstream out;
        out << "Merge stopped due to conflicts:\n";
        for (const auto& path : conflicts) out << "  " << path << "\n";
        return {1, out.str()};
    }
    if (changed.empty()) return {0, "Already up to date."};

    restoreSnapshot(merged);
    Commit mergeCommit;
    mergeCommit.parent = currentHead;
    mergeCommit.message = "Merge branch " + branchName + " into " + current;
    mergeCommit.timestamp = nowIso();
    mergeCommit.branch = current;
    mergeCommit.files = merged;
    std::ostringstream material;
    material << mergeCommit.parent << '\n' << otherHead << '\n' << mergeCommit.message << '\n' << mergeCommit.timestamp << '\n';
    for (const auto& entry : mergeCommit.files) material << entry.first << '\t' << entry.second << '\n';
    mergeCommit.id = hashContent(material.str());
    writeCommit(mergeCommit);
    setBranchHead(current, mergeCommit.id);
    clearIndex();

    std::ostringstream out;
    out << "Merged " << branchName << " into " << current << " as " << mergeCommit.id.substr(0, 12) << "\n";
    out << "Applied files:\n";
    for (const auto& path : changed) out << "  " << path << "\n";
    return {0, out.str()};
}

CommandResult MiniGit::recent() {
    const auto tracked = readHeadFiles();
    if (tracked.empty()) return {0, "No tracked files."};

    using Item = std::pair<fs::file_time_type, std::string>;
    std::priority_queue<Item> heap;
    for (const auto& entry : tracked) {
        const fs::path full = root_ / fs::path(entry.first);
        if (fs::exists(full)) heap.push({fs::last_write_time(full), entry.first});
    }

    std::ostringstream out;
    out << "Recently modified tracked files:\n";
    while (!heap.empty()) {
        out << "  " << heap.top().second << "\n";
        heap.pop();
    }
    return {0, out.str()};
}

CommandResult MiniGit::help() const {
    return {0,
        "MiniGit++ - Git-inspired version control in C++\n\n"
        "Commands:\n"
        "  minigit init\n"
        "  minigit add <file>\n"
        "  minigit commit -m \"message\"\n"
        "  minigit status\n"
        "  minigit log\n"
        "  minigit diff <file>\n"
        "  minigit checkout <commit-id> <file>\n"
        "  minigit branch <name>\n"
        "  minigit checkout-branch <name>\n"
        "  minigit merge <branch>\n"
        "  minigit recent\n"
        "  minigit help"};
}

bool MiniGit::isRepo() const {
    return fs::exists(repo_) && fs::exists(repo_ / "HEAD");
}

std::string MiniGit::currentBranch() const {
    return trimCr(readText(repo_ / "HEAD"));
}

std::string MiniGit::headCommitId() const {
    const fs::path ref = repo_ / "refs" / currentBranch();
    if (!fs::exists(ref)) return "";
    std::string id = trimCr(readText(ref));
    id.erase(std::remove(id.begin(), id.end(), '\n'), id.end());
    return id;
}

void MiniGit::setBranchHead(const std::string& branchName, const std::string& commitId) const {
    writeText(repo_ / "refs" / branchName, commitId + "\n");
}

std::map<std::string, std::string> MiniGit::readIndex() const {
    std::map<std::string, std::string> index;
    const fs::path path = repo_ / "index";
    if (!fs::exists(path)) return index;
    std::stringstream ss(readText(path));
    std::string line;
    while (std::getline(ss, line)) {
        line = trimCr(line);
        if (line.empty()) continue;
        const auto parts = splitTab(line);
        if (parts.size() == 2) index[unescapeField(parts[0])] = parts[1];
    }
    return index;
}

void MiniGit::writeIndex(const std::map<std::string, std::string>& index) const {
    std::ostringstream out;
    for (const auto& entry : index) {
        out << escapeField(entry.first) << '\t' << entry.second << '\n';
    }
    writeText(repo_ / "index", out.str());
}

void MiniGit::clearIndex() const {
    writeText(repo_ / "index", "");
}

Commit MiniGit::readCommit(const std::string& id) const {
    const fs::path path = repo_ / "commits" / (id + ".commit");
    if (!fs::exists(path)) {
        throw std::runtime_error("Unknown commit: " + id);
    }

    Commit commitData;
    commitData.id = id;
    std::stringstream ss(readText(path));
    std::string line;
    while (std::getline(ss, line)) {
        line = trimCr(line);
        if (line == "--") break;
        const auto pos = line.find('=');
        if (pos == std::string::npos) continue;
        const std::string key = line.substr(0, pos);
        const std::string value = unescapeField(line.substr(pos + 1));
        if (key == "id") commitData.id = value;
        else if (key == "parent") commitData.parent = value;
        else if (key == "message") commitData.message = value;
        else if (key == "timestamp") commitData.timestamp = value;
        else if (key == "branch") commitData.branch = value;
    }
    while (std::getline(ss, line)) {
        line = trimCr(line);
        if (line.empty()) continue;
        const auto parts = splitTab(line);
        if (parts.size() == 2) commitData.files[unescapeField(parts[0])] = parts[1];
    }
    return commitData;
}

void MiniGit::writeCommit(const Commit& commitData) const {
    std::ostringstream out;
    out << "id=" << commitData.id << '\n';
    out << "parent=" << commitData.parent << '\n';
    out << "message=" << escapeField(commitData.message) << '\n';
    out << "timestamp=" << commitData.timestamp << '\n';
    out << "branch=" << escapeField(commitData.branch) << '\n';
    out << "--\n";
    for (const auto& entry : commitData.files) {
        out << escapeField(entry.first) << '\t' << entry.second << '\n';
    }
    writeText(repo_ / "commits" / (commitData.id + ".commit"), out.str());
}

std::map<std::string, std::string> MiniGit::readHeadFiles() const {
    const std::string id = headCommitId();
    if (id.empty()) return {};
    return readCommit(id).files;
}

std::string MiniGit::storeBlob(const std::string& content) const {
    const std::string hash = hashContent(content);
    const fs::path objectPath = repo_ / "objects" / (hash + ".blob");
    if (!fs::exists(objectPath)) {
        writeText(objectPath, content);
    }
    return hash;
}

std::string MiniGit::readBlob(const std::string& hash) const {
    return readText(repo_ / "objects" / (hash + ".blob"));
}

std::string MiniGit::hashContent(const std::string& content) {
    unsigned long long h1 = 1469598103934665603ull;
    unsigned long long h2 = 1099511628211ull;
    for (unsigned char ch : content) {
        h1 ^= ch;
        h1 *= 1099511628211ull;
        h2 += (h2 << 5) + ch + (h2 >> 2);
    }
    std::ostringstream out;
    out << std::hex << std::setw(16) << std::setfill('0') << h1
        << std::setw(16) << std::setfill('0') << h2;
    return out.str();
}

std::string MiniGit::nowIso() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t raw = std::chrono::system_clock::to_time_t(now);
    std::tm local{};
#if defined(_WIN32) && !defined(__MINGW32__)
    localtime_s(&local, &raw);
#else
    const std::tm* converted = std::localtime(&raw);
    if (converted != nullptr) local = *converted;
#endif
    std::ostringstream out;
    out << std::put_time(&local, "%Y-%m-%d %H:%M:%S");
    return out.str();
}

std::vector<fs::path> MiniGit::workingFiles() const {
    std::vector<fs::path> files;
    for (const auto& entry : fs::recursive_directory_iterator(root_)) {
        if (!entry.is_regular_file()) continue;
        const auto path = entry.path();
        if (isIgnoredPath(path)) continue;
        files.push_back(path);
    }
    std::sort(files.begin(), files.end());
    return files;
}

std::set<std::string> MiniGit::trackedAndStagedFiles() const {
    std::set<std::string> known;
    const auto headFiles = readHeadFiles();
    const auto indexFiles = readIndex();
    for (const auto& entry : headFiles) known.insert(entry.first);
    for (const auto& entry : indexFiles) known.insert(entry.first);
    return known;
}

bool MiniGit::isIgnoredPath(const fs::path& path) const {
    const std::string relative = fs::relative(path, root_).generic_string();
    std::stringstream ss(relative);
    std::string value;
    while (std::getline(ss, value, '/')) {
        if (value == ".git" || value == ".minigit" || value == "build" || value == ".vscode") {
            return true;
        }
    }
    return false;
}

fs::path MiniGit::normalizeUserPath(const std::string& file) const {
    fs::path path(file);
    if (path.is_relative()) path = root_ / path;
    return fs::weakly_canonical(path);
}

std::string MiniGit::commonAncestor(std::string left, std::string right) const {
    std::unordered_set<std::string> seen;
    while (!left.empty()) {
        seen.insert(left);
        left = readCommit(left).parent;
    }
    while (!right.empty()) {
        if (seen.find(right) != seen.end()) return right;
        right = readCommit(right).parent;
    }
    return "";
}

void MiniGit::restoreSnapshot(const std::map<std::string, std::string>& files) const {
    for (const auto& entry : files) {
        writeText(root_ / fs::path(entry.first), readBlob(entry.second));
    }
}

std::vector<std::string> MiniGit::splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::stringstream ss(text);
    std::string line;
    while (std::getline(ss, line)) {
        lines.push_back(trimCr(line));
    }
    if (!text.empty() && text.back() == '\n') {
        lines.emplace_back("");
    }
    return lines;
}

} // namespace minigit
