# TissDB bugs encountered by the glia plugin

While building the TissDB plugin, glia met four bugs and one weakness in TissDB (`quanta_tissu/tissdb`, as uploaded on 2026-12-29). Each entry gives what happens, its cause in the source, what glia does about it now, and what it would take to fix it in TissDB.

The fixes for the first two were tried on a scratch copy of TissDB, built with its own Makefile. The results are in [The experiment](#the-experiment). Nothing in the quanta_tissu checkout was changed.

| # | Bug | Effect on glia | glia's workaround | Fix size |
|---|-----|----------------|-------------------|----------|
| 1 | The write-ahead log can't be read after a restart | Every record is lost when the server restarts | Restores the newest SQL backup into a server it had to start | Small: one file |
| 2 | A quoted text in SQL that looks like a time becomes one | `'50'` comes back as `49-12-31T00:00:00Z`, `'1'` as an invalid `_id` | Sends every value as a `?` parameter | Small: one function |
| 3 | Deleting a database that isn't there is a 500 | An error where there is nothing to do | Lists the databases first | Small |
| 4 | A log that can't be read is a warning, and the server starts empty | Lost data looks like an empty database | Counts the files, and restores | Small |
| 5 | The encryption key and the API tokens are built in | Any local user can read and change glia's data | Binds to 127.0.0.1 only | Medium |

## 1. The write-ahead log can't be read after a restart

**What happens.** Records written through the REST API or SQL are gone after the server restarts, whether it was stopped with Ctrl+C (SIGINT), SIGTERM or killed. The databases and collections come back, as directories, but empty. The server's log says:

```
WAL entry decryption failed. Recovery may be incomplete.
```

**Cause.** Each WAL entry is encrypted with a data key that `storage/wal.cpp` asks for with `get_kms_instance().get_dek("wal_key")`. In `crypto/kms.cpp`, `get_dek` makes a new key with `generate_new_dek` the first time a name is asked for, from `std::random_device`, and keeps it, encrypted with the master key, in the member `encrypted_deks_`. That map is in memory only. A restarted server draws a different key, so `WriteAheadLog::recover` can decrypt none of the entries written before.

Records are only in memory and in the WAL: `LSMTree::shutdown` calls `save_collections`, which saves each collection's indexes (`indexes.meta`) but not its records. So nothing else on disk holds them.

The SSTable code (`storage/sstable.cpp`) gets its keys the same way, with `get_dek(collection_name)`, so SSTables written by one process couldn't be read by the next either, once anything writes them.

**Fix.** Either of these:

- **Keep the key.** When the WAL is opened, read `wal.key` beside `wal.log`. If there is none, generate a key, encrypt it with the master key (`encrypt_dek`), and write it there with owner-only permissions. Give `KeyManagementSystem` a way to load an encrypted key (`load_dek(name, encrypted)`), and do the same for each collection's SSTable key, beside its files. About 60 lines in `kms.cpp`, `wal.cpp` and `sstable.cpp`.
- **Derive the key.** Compute the WAL's key from the master key and a label (`"wal"`), for example with HMAC-SHA-256 as an HKDF. No file to keep, but every server with the same master key has the same WAL key, and changing the master key makes old logs unreadable. The experiment did this, with a simple XOR derivation that is only good enough to show the cause.

Keeping the key is the better fix. Tests to add in `tests/db`: write, stop with SIGINT, start, read. Write, `kill -9`, start, read. A WAL whose key file is missing is refused (see 4).

Separately, the WAL is never compacted: nothing writes the memtable to SSTables and truncates the log. It grows with every write, and a restart replays all of it. That isn't a correctness bug, but with 1 fixed it becomes the next thing to do.

## 2. A quoted text in SQL that looks like a time becomes one

**What happens.** In `INSERT`, and anywhere else an expression is parsed, a string literal that `std::get_time` can partly read as `%Y-%m-%dT%H:%M:%S` becomes a timestamp:

| Written | Stored |
|---------|--------|
| `'2026-05-27'` | `2026-05-27T00:00:00Z` |
| `'50'` | `49-12-31T00:00:00Z` |
| `'1'` | `0-12-31T00:00:00Z` |
| `'1.0'` | `1.0`, as it happens |

As an `_id`, `'1'` is refused with "`_id must be a string or a number`", because it is neither once it has been turned into a time. glia met this when `data/rules.xml`'s `log_limit` of `50` came back as a date, and when `qtl.xml`'s `createdAt` did.

**Cause.** `query/parser.cpp`, in the primary expression parser:

```cpp
} else if (token.type == Token::Type::STRING_LITERAL) {
    if (auto ts = try_parse_timestamp(token.value)) {
        return Literal{*ts};
    }
    return Literal{token.value};
```

`Parser::try_parse_timestamp` only checks `ss.fail()` after `std::get_time`, and libstdc++'s `get_time` accepts a partial match: it stops at the first field that doesn't fit, without failing.

Values sent as parameters (`?` and a `params` array) and documents stored with `PUT` are kept as they are.

**Fix.** Leave a quoted text a text:

```cpp
} else if (token.type == Token::Type::STRING_LITERAL) {
    return Literal{token.value};
```

The parser already reads `TIMESTAMP '...'`, `DATETIME '...'`, `DATE '...'` and `TIME '...'` as times, and `query/executor_common.cpp` already reads a text as a time where it is compared with a time (lines 261, 306, 491, 573, 589 and 1102). So `WHERE created_at > '2026-01-01T00:00:00'` keeps working. What changes is that a time stored by `INSERT` needs the `TIMESTAMP` keyword, or a column whose schema says it holds times. If that matters, make the conversion depend on the column's type in `executor_insert.cpp` rather than on the text.

Also make `try_parse_timestamp` require the whole text to be read (`ss.peek() == EOF` after the optional fraction and zone), so that `'50'` can't be a time anywhere.

A one-line change, plus the stricter check. Tests: `INSERT` of `'50'`, `'1'` and `'2026-05-27'` come back as texts. `'1'` is accepted as an `_id`. A comparison with `TIMESTAMP '...'` still matches.

## 3. Deleting a database that isn't there is a 500

**What happens.** `DELETE /nope` answers `500 Internal Server Error`, "Server error: Database 'nope' not found."

**Cause.** `DatabaseManager::delete_database` (`storage/database_manager.cpp`) throws `std::runtime_error` for a database that isn't there, and `api/http_server.cpp` turns any exception it doesn't know into a 500. Collections get a 404 for the same case, as their handler catches the error.

**Fix.** In the `DELETE /<db>` handler, answer `404 Not Found` when `database_exists` is false, before calling `delete_database`. Better, give the storage layer a `NotFound` exception type that the server maps to 404 everywhere. A few lines, or a small change across the handlers for the exception type.

## 4. A log that can't be read is a warning, and the server starts empty

**What happens.** With 1 in place, the server prints "WAL entry decryption failed. Recovery may be incomplete." and serves an empty database, answering `/_health` with OK. A client can't tell lost data from no data.

**Cause.** `WriteAheadLog::recover` writes the message to `std::cerr` and goes on.

**Fix.** Stop with a non-zero exit status and say which file couldn't be read, unless a flag such as `--discard-unreadable-wal` is given. Keep the unreadable log (rename it to `wal.log.unreadable-TIME`) rather than appending to it. Small.

## 5. The encryption key and the API tokens are built in

Not a bug, but worth knowing:

- The master key is a constant in `storage/wal.cpp`, `{0x01, ..., 0x10}`, with a comment saying it should be loaded from a secure configuration.
- The tokens `static_test_token` (administrator) and `read_only_token` are built into `auth/token_manager.cpp`. TissDB's README says so.
- `KeyManagementSystem::encrypt` is, by its own comment, a placeholder, not AEAD encryption.

So the encryption doesn't protect the data from anyone who has the binary, and any process on the computer can read and change glia's records through the port. glia's plugin binds TissDB to 127.0.0.1 (its default) and never to other interfaces.

**Fix.** Read the master key and the tokens from files given on the command line (`--key-file`, `--token-file`) or from the environment, and refuse to start without them, or generate them at first start into the data directory, readable by the owner only. glia would then pass its own token file. Medium: the server, `TokenManager` and the docs, and every client that uses the built-in token.

## The experiment

On a copy of quanta_tissu in a scratch directory:

1. In `storage/wal.cpp`, both `get_kms_instance().get_dek("wal_key")` calls were replaced with a `wal_key()` derived from the master key.
2. In `query/parser.cpp`, a string literal was left a string, as under 2 above.

Built with `make` (about 70 seconds), then:

```text
INSERT INTO t (_id, v, d) VALUES ('a', '50', '2026-05-27'), ('b', '1', 'x')
SELECT * FROM t                      -> a: v=50, d=2026-05-27;  b: v=1, d=x    (texts kept)
SELECT _id FROM t WHERE d = TIMESTAMP '2026-05-27T00:00:00'  -> a           (comparison still works)
-- stopped with SIGINT, started again
SELECT * FROM t                      -> both records, no decryption failure
INSERT 'c', then kill -9, then started again
SELECT _id FROM t                    -> a, b, c
```

With both fixes in TissDB, glia's plugin could drop its workarounds: restoring a backup whenever it starts the server (`ensureServing` in `src/util/tissdb_service.cpp`), and sending values as parameters (`insertRows` and `restoreSqlBackup` in `src/util/tissdb_store.cpp`). It would keep using parameters anyway, as they're the safe way to send values.
