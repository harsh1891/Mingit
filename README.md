# MiniGit++

MiniGit++ is a Git-inspired version control system implemented in C++17. It is intentionally smaller than Git, but it keeps the interview-worthy parts: repository initialization, staging, content-addressed snapshots, commits, status inspection, line-level diffs, rollback, branches, simple merge, and persistent metadata.

## Why This Project Exists

Most student version-control projects keep everything in memory or expose generic commands such as `SNAPSHOT` and `ROLLBACK`. MiniGit++ uses a Git-like CLI and persists repository state on disk, so history survives after the program exits.

## Architecture

MiniGit++ stores all repository data in a `.minigit/` directory:

```text
.minigit/
  objects/        saved file contents, addressed by hash
  commits/        commit metadata and file snapshots
  refs/           branch pointers
  HEAD            active branch name
  index           staging area
```

Each commit stores:

```text
commit id
parent commit id
message
timestamp
branch
file path -> blob hash
```

## Commands

```bash
minigit init
minigit add <file>
minigit commit -m "message"
minigit status
minigit log
minigit diff <file>
minigit checkout <commit-id> <file>
minigit branch <name>
minigit checkout-branch <name>
minigit merge <branch>
minigit recent
minigit help
```

## Example

```bash
minigit init
echo "hello" > notes.txt
minigit add notes.txt
minigit commit -m "initial notes"

echo "hello world" > notes.txt
minigit status
minigit diff notes.txt

minigit add notes.txt
minigit commit -m "update notes"
minigit log
```

## Build On Windows

```powershell
cmake -S . -B build
cmake --build build --config Release
.\build\Release\minigit.exe help
```

If your generator does not create a `Release` folder, run:

```powershell
.\build\minigit.exe help
```

On older MinGW installations, a direct compile also works:

```powershell
.\build.bat
.\minigit.exe help
```

The source is C++17-ready and also contains a small filesystem compatibility layer for older MinGW distributions.

## Smoke Test

```powershell
cmake -S . -B build
cmake --build build --config Release
.\tests\smoke.ps1
```

The smoke test creates a temporary sandbox under `tests/sandbox/`, exercises commits, diff, branching, merging, log, and recent-file ranking.

## Data Structures And Concepts Used

- Content hashing for immutable file blobs
- Map-backed staging index and commit snapshots
- Parent-pointer commit history
- Branch references
- Priority queue for recent tracked files
- Longest common subsequence based line diff
- File-system persistence and command-line parsing

## Resume Version

**MiniGit++ - Git-Inspired Version Control System in C++**

- Built a Git-inspired version control system in C++ supporting staging, commits, rollback, diff, branch management, and simple merge workflows with persistent repository metadata.
- Implemented content-addressed file snapshots using hashing, commit history tracking, branch pointers, and custom data-structure-backed version lookup.
- Designed a robust command-line interface with status inspection, recent-file tracking, line-level diffs, and clear error handling for reproducible developer workflows.
