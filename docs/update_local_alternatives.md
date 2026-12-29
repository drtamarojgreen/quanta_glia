# Update Local without a scratch repository

Update Local (`src/util/local_update.cpp`) works in a throwaway bare repository, `scratch.git`, made in a private temporary directory for each run. Its object store borrows the local repository's through `objects/info/alternates`, and its work tree is pointed at the source with `--work-tree`. This note looks at what else could do the same job, and what each would cost.

## What the scratch repository does for Update Local

Any replacement has to keep these:

1. **The source needn't be a repository, and its `.git` is never used.** The source's files are listed with `ls-files --others --exclude-standard` over an empty index, so its `.gitignore` rules apply without any git metadata in it.
2. **Nothing is written before the user agrees.** Hashing a file writes a blob. In the scratch repository those blobs, and its index, are in the temporary directory. The local repository's index, staging area and objects are untouched by a preview, or by a cancel.
3. **Files are hashed as the local repository would commit them.** `core.autocrlf`, `core.eol`, `core.filemode`, `core.symlinks` and `core.ignorecase` are passed on, and the index is first loaded with the committed entries, so committed line endings and modes are kept.
4. **All or nothing.** The before and after trees become one patch (`diff-tree --binary`), and `git apply` checks every file before it writes any.
5. **Staged work stays staged.** The commit is `commit --only` with the updated paths.

## The alternatives

### 1. A temporary index in the local repository

```bash
GIT_INDEX_FILE=$TMP/index git -C LOCAL read-tree HEAD
GIT_INDEX_FILE=$TMP/index git -C LOCAL --work-tree=SOURCE add -A     # hashes the source
GIT_INDEX_FILE=$TMP/index git -C LOCAL write-tree                     # the after tree
git -C LOCAL diff-tree -p --binary HEAD AFTER | git -C LOCAL apply
```

- **Keeps:** 1 (the source's ignore rules count, as the source is the work tree), 3 (the local repository's own settings, with no `-c` to pass on), 4 and 5.
- **Loses:** 2, partly. `add` writes the source's blobs, and `write-tree` a tree, into the local repository's object store before the user agrees. They're unreachable, so `git gc` prunes them after two weeks, and they can't be seen in `git status`, but a preview does write to the repository. Hooks don't run for `add`, `write-tree` or `diff-tree`.
- **Cost:** small. Most of the `Engine` stays, with `--git-dir=scratch.git` replaced by `GIT_INDEX_FILE`. The alternates, `info/exclude` and `info/attributes` copying go away, as the local repository's own are used.

This is the closest replacement, and the one to take if the scratch directory itself is the problem (a full temporary disk, or an antivirus that scans it).

### 2. Hash without writing: `hash-object` without `-w`

```bash
GIT_INDEX_FILE=$TMP/empty git -C LOCAL --work-tree=SOURCE ls-files -z --others --exclude-standard   # the source's files
git -C LOCAL hash-object --stdin-paths --path=... < files                                          # their blob ids
git -C LOCAL ls-tree -r -z HEAD                                                                    # the local ones
```

- **Keeps:** 1, 2 (nothing is written: `hash-object` without `-w` only computes ids, and `ls-files` doesn't write its index) and 3 (`--path` applies the local repository's attributes and conversion).
- **Loses:** 4. Without the blobs in an object store there is no patch for `git apply`, so the files have to be copied with `std::filesystem`, one at a time: written beside each file and renamed over it. A failure part way leaves some files updated. Checking every destination first (what `git apply` does) can be done by hand, but that's more code to get right: directories that become files, links, permissions.
- **Cost:** medium. The comparison gets simpler, the writing more complicated, and the commit needs `git add` of each path before `commit --only`.

### 3. A temporary worktree: `git worktree add`

```bash
git -C LOCAL worktree add --detach $TMP/wt HEAD
# copy SOURCE over $TMP/wt, leaving ignored files out
git -C $TMP/wt add -A && git -C $TMP/wt commit -m "Update from SOURCE"
git -C LOCAL merge --ff-only <that commit>       # or checkout it, when the work tree is clean
git -C LOCAL worktree remove $TMP/wt
```

- **Keeps:** 3 and 4. Git writes the local work tree itself, at the merge, so links, case-only renames and line endings are handled as git does for any checkout. The two Windows problems fixed in this release (`core.symlinks=false` and `core.ignorecase=true`) wouldn't arise.
- **Loses:** 2 (the commit exists before the user has agreed to anything but the preview, though it can be left unmerged) and 5 in spirit. The merge refuses if a file it changes has local changes, instead of Update Local's per-file "left as it is". It registers a worktree in `.git/worktrees` until it's removed, and a crash leaves one behind (`git worktree prune` cleans it).
- **Cost:** large, as the preview, the per-file skipping and the commit step all change. It also isn't "without a repository": a worktree is a second checkout of the same one.

### 4. Compare in C++, without git

Walk both trees, compare the bytes, and write the differences.

- **Loses:** 1 and 3 unless they're written again: git's ignore rules (negations, `**`, directory rules, per-directory files, global excludes), `.gitattributes`, `text=auto` detection, `autocrlf` and the "committed CRLF stays CRLF" rule. Getting these exactly right is most of the work, and a mismatch shows every file as changed, or worse, none.
- **Cost:** large, and the riskiest.

### 5. libgit2

Link libgit2 and do the scratch work in memory: an in-memory index, `git_blob_create_from_workdir`, and an ODB backend that keeps new objects in memory.

- **Keeps:** everything, with no temporary repository on disk and no `git` processes, which also makes Update Local faster on Windows.
- **Loses:** libgit2's conversion and ignore handling differs from git's in corners, and it would be the project's first library dependency (RESTRICTIONS.md allows standard C++, Qt, and forbids some kinds of library by name; libgit2 isn't one of them, but every installer would need it).
- **Cost:** large: a new dependency in CMake, the Makefile, `install.sh`, `install.ps1` and `setup.ps1`.

## Summary

| | Nothing written before agreeing | Source's ignore rules | Local conversion | All or nothing | Effort |
|---|---|---|---|---|---|
| Scratch repository (now) | Yes | Yes | Yes, passed on | Yes | — |
| 1. Temporary index | Objects only, pruned by gc | Yes | Yes, its own | Yes | Small |
| 2. `hash-object` without `-w` | Yes | Yes | Yes | No, file by file | Medium |
| 3. Temporary worktree | A commit, unmerged | Copying must apply them | Yes, git writes | Yes | Large |
| 4. C++ only | Yes | Reimplemented | Reimplemented | By hand | Large |
| 5. libgit2 | Yes | libgit2's | libgit2's | Yes | Large |

Option 1 is the one worth doing, if the scratch repository should go: the same design with less setup, at the price of a few unreachable objects in the local repository. Option 3 is worth knowing about for a different reason: it is the only one where git itself writes the local files, which would make Windows link and letter-case handling git's problem rather than Update Local's.
