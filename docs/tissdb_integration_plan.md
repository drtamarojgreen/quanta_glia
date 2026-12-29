# Implementation Plan: Integrating QuantaGlia with TissDB for Knowledge Base Management

## Goal
Connect QuantaGlia's knowledge-base pipeline (`init`, `harvest`, `annotate`, `prune`, `report`, `audit`, and the TUI Dashboard/Explorer/Analytics views) to **TissDB** as a structured, queryable backend while keeping the existing local `./knowledge_base` directory backend intact and zero-dependency.

---

## Architecture Overview

```mermaid
flowchart LR
    CLI["glia CLI & TUI\n(init, harvest, annotate, prune, report, kb, status)"]
    Iface["glia::storage::KnowledgeStore\n(abstract backend interface)"]
    FS["FilesystemKnowledgeStore\n(./knowledge_base/ default)"]
    Tiss["TissDbKnowledgeStore\n(HTTP/1.1 + TissQL client)"]
    Server["TissDB Instance\n(kb_documents, kb_annotations,\nkb_bundles, kb_prune_events, kb_audit)"]

    CLI --> Iface
    Iface --> FS
    Iface --> Tiss
    Tiss <-->|"REST + TissQL (JSON)"| Server
```

### Configuration (`config.yaml` + Environment)
Add optional settings to `glia::config::Config` (`src/config/config.h`, `src/config/config.cpp`):
- `kb_backend`: `filesystem` (default) or `tissdb`
- `tissdb_url`: base endpoint (default `http://127.0.0.1:9876`)
- `tissdb_db`: database / namespace name (default `quanta_glia`)
- `tissdb_timeout_ms`: socket connect/read timeout in ms (default `3000`)
- Auth token read strictly from environment variable `GLIA_TISSDB_TOKEN` (never committed to `config.yaml`).

---

## TissDB Collections & Document Schema

| Collection | Document Key | Fields | Producers / Consumers |
|---|---|---|---|
| `kb_documents` | `<repo>/<relpath>` | `repo`, `path`, `ext`, `content`, `sha256`, `lines`, `commit_sha`, `harvested_at` | `Harvester`, `Reporter`, `glia kb query`, `glia kb sync` |
| `kb_annotations` | `<repo>` | `repo`, `tags[]`, `headings[]`, `doc_count`, `updated_at` | `Annotator`, `Curator`, `Pruner`, `Reporter` |
| `kb_bundles` | `<bundle_name>` | `name`, `repos[]`, `curated_at` | `Curator`, TUI `Explorer` / `Analytics` |
| `kb_prune_events` | `<repo>@<epoch_ms>` | `repo`, `score`, `decision`, `dry_run`, `archive_path`, `timestamp` | `Pruner`, `Reporter`, TUI `Audit Trail` |
| `kb_audit` | `<epoch_ms>-<seq>` | `command`, `actor`, `exit_code`, `duration_ms`, `timestamp` | `AuditCommand`, `TriggerEngine`, TUI `Analytics` |

---

## Module & Command Plan

### Phase A: Storage Abstraction (`src/storage/`)
1. Add `src/storage/knowledge_store.h` defining `KnowledgeStore`:
   - `bool ping(std::string& detail)`
   - `bool ensureSchema()`
   - `bool upsertDocument(const KbDocument& doc)`
   - `std::vector<KbDocument> listDocuments(const std::string& repoFilter = "")`
   - `bool upsertAnnotation(const glia::annotate::Annotation& ann)`
   - `std::vector<glia::annotate::Annotation> listAnnotations()`
   - `bool upsertBundle(const glia::curate::KnowledgeBundle& bundle)`
   - `bool recordPruneEvent(const PruneEvent& ev)`
   - `bool removeRepo(const std::string& repoName)`
   - `std::string queryRaw(const std::string& tissql)`
2. Implement `FilesystemKnowledgeStore` (`src/storage/fs_knowledge_store.cpp`) preserving 100% of current `./knowledge_base/` behavior.
3. Add factory `KnowledgeStore::open(const glia::config::Config& cfg)` selecting `FilesystemKnowledgeStore` or `TissDbKnowledgeStore`.

### Phase B: Cross-Platform TissDB Client (`src/storage/tissdb_client.{h,cpp}` & `tissdb_store.{h,cpp}`)
1. Implement a compact, zero-dependency HTTP/1.1 client using WinSock2 (`ws2_32` on Windows) and POSIX sockets (`sys/socket.h` on Linux/macOS) with bounded connect/read timeouts (`tissdb_timeout_ms`).
2. Implement clean JSON encoding/decoding helpers for `KbDocument`, `Annotation`, `KnowledgeBundle`, and `PruneEvent` (no external JSON library required).
3. Implement `TissDbKnowledgeStore`:
   - `ensureSchema()` creates the 5 collections idempotently.
   - `upsertDocument()` deduplicates by `sha256` before writing so repeated `harvest` runs stay fast and idempotent.
   - `queryRaw()` executes TissQL queries and formats rows for CLI/TUI tables.
   - Clear error reporting when TissDB is unreachable (never silently fakes success).

### Phase C: Command Integration & Offline Sync (`glia kb`)
1. Wire `init`, `harvest`, `annotate`, `prune`, and `report` commands through `KnowledgeStore::open(config)`.
2. Add `src/app/glia_kb_cmd.{h,cpp}` (`glia kb`, registered in `data/rules.xml`, `glia_main.cpp`, `main.cpp`, `CMakeLists.txt`, `Makefile`):
   - `glia kb status` — checks active backend (`filesystem` or `tissdb`), endpoint health, and collection document counts.
   - `glia kb query "<TissQL>"` — runs a TissQL query and renders a formatted table.
   - `glia kb push` — syncs local `./knowledge_base/` documents and annotations up into TissDB.
   - `glia kb pull` — exports TissDB `kb_documents` back into local `./knowledge_base/` for offline inspection.
   - `glia kb bundles` — runs `Curator::suggestBundles()` over stored `kb_annotations` and persists to `kb_bundles`.

### Phase D: TUI Integration (`src/app/status_cmd.cpp`)
1. Update `runSystemChecks()` so the **Knowledge Base** row checks `KnowledgeStore::ping()` when `kb_backend: tissdb` (showing `OK (TissDB: N docs)` or `Unreachable`).
2. Display live collection counts and curated bundles in `Analytics` (`A`) and allow inspecting knowledge-base entries alongside `rules.xml` in `Explorer` (`5`).

---

## Verification Plan (Zero Violations, Zero New Bypasses)
1. **Unit tests (`tests/unit/test_tissdb_store.cpp`):**
   - JSON serialization/deserialization round-trips, URL parser, SHA-256 dedupe, and `FilesystemKnowledgeStore` parity.
   - Local loopback mock HTTP server test exercising `TissDbKnowledgeStore` (`ping`, `ensureSchema`, `upsertDocument`, `listDocuments`, `upsertAnnotation`, `removeRepo`, `queryRaw`, timeout handling).
2. **BDD tests (`tests/bdd/test_kb_tissdb_bdd.py`):**
   - Spins up an ephemeral Python `http.server` simulating TissDB endpoints, configures `config.yaml` (`kb_backend: tissdb`), and drives `glia init`, `glia harvest`, `glia annotate`, `glia kb status/query/push/pull`, `glia prune --dry-run`, and `glia status` dashboard health check.
3. **SDD & Audit:**
   - Add `tissdb_kb_verified = 1` fact in `tests/sdd/facts/glia_audit.fact`.
   - Maintain `total_restrictions_violations = 0`, `glia_health_index = 1`, and zero added `data/bypass.xml` entries.
