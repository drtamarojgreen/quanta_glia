# Design: installing TissDB with glia

A flag for `install.sh` and `install.ps1` that installs TissDB first, then glia, and turns the TissDB plugin on, so that a new installation keeps its data in TissDB from the start. This was the design. It is now in both installers, as described here, with `glia tissdb restart` for a second run; the tests below were run with `sh install.sh` and with `pwsh install.ps1` on Linux.

## The flag

| `install.sh` | `install.ps1` | Environment | Meaning |
|--------------|---------------|-------------|---------|
| `--with-tissdb` | `-WithTissdb` | `GLIA_WITH_TISSDB=1` | Install TissDB and turn the plugin on |
| `--tissdb-source DIR` | `-TissdbSource DIR` | `GLIA_TISSDB_SOURCE` | A quanta_tissu checkout to build from. Without it, `https://github.com/drtamarojgreen/quanta_tissu.git` is cloned into `~/.glia/tissdb/src` |
| `--tissdb-port N` | `-TissdbPort N` | `GLIA_TISSDB_PORT` | The port, 9876 unless given |
| `--tissdb-repository DIR` | `-TissdbRepository DIR` | `GLIA_TISSDB_REPOSITORY` | The repository whose `data` directory goes into TissDB. Without it, the glia checkout being installed, if it is one that stays (see below) |

`--with-tissdb` is implied by any of the other three. The names follow the installers' existing options (`--with-tests`, `--source`, `--repo`), and every option has an environment variable, as `irm ... | iex` and `curl ... | sh` can't pass options.

## The steps

With the flag, the installer's five steps become eight. TissDB comes first, because it's the part most likely to fail (it needs make, a C++17 compiler and maybe the network), and it's better to fail before the longer glia build.

```text
[1/8] Locating QuantaGlia source...
[2/8] Locating the TissDB source...          clone, or check --tissdb-source
[3/8] Building TissDB...                     make -C SRC/tissdb BUILD_DIR=~/.glia/tissdb/build
[4/8] Checking toolchain and building glia...
[5/8] Running verification tests...          or skipping them, as now
[6/8] Installing glia binary and rules...
[7/8] Turning the TissDB plugin on...        glia tissdb on --source=local --path=SRC --port=N --yes
[8/8] Configuring PATH and verifying installation...
```

Step 7 calls the installed glia, so the plugin is set up exactly as File > Plugins sets it up. There's one installer flow, in `src/app/tissdb_plugin.cpp`, not one in C++ and two more in shell and PowerShell. `glia tissdb on` builds TissDB again, but `make` finds it up to date, as step 3 used the same `BUILD_DIR`. Its own six steps are printed under step 7, so every step is still named.

Step 8 adds `glia tissdb status` to the smoke tests and checks `tissdb_plugin_on = 1` and `tissdb_server_answers = 1`.

## "Default": which repository's data

The plugin keeps one repository's `data` directory, and the installer has to say which:

- **`--tissdb-repository DIR`**, when given.
- **The glia checkout being installed**, when the installer was run from one (`sh install.sh` in a clone, or `--source DIR`). That's the repository whose `data` the plugin was written for.
- **Not the temporary clone.** When the installer clones glia itself (`curl ... | sh` from anywhere), the clone is deleted at the end, and a plugin pointing at it would point at nothing. Then step 7 installs TissDB but leaves the plugin off, and says:

  ```text
  TissDB is installed. Turn the plugin on in your glia checkout: cd ~/src/quanta_glia && glia tissdb on
  ```

  `glia tissdb on` then finds `installed=yes` and a built server, and offers Restore Backup or New Installation. With no backups yet, it goes straight to the installer. That already works today, since it takes a source path.

## Installing again

Running the installer again with the flag, when the plugin is already on, mustn't import `data` again: that would replace records changed in TissDB with the files, which the plugin no longer reads. So step 7 looks at `glia tissdb status` first:

| Plugin | What step 7 does |
|--------|------------------|
| Not installed | `glia tissdb on ... --yes` |
| Installed, off | Nothing. Says that `glia tissdb on` restores the last backup or installs afresh, as the user chooses |
| On | Replaces the server: `glia tissdb off --yes` would export, which isn't wanted either. Instead: write a backup, stop the server, copy the new build over `~/.glia/tissdb/bin/tissdb`, and let glia start it and restore the backup at its next read. That needs a `glia tissdb restart` command, which doesn't exist yet |

## Uninstalling

`--uninstall` with the plugin on runs `glia tissdb off --yes` first, so the data directory gets the database's records back, and a backup is written, before the server and glia go. `~/.glia/tissdb` (backups, log, build) is left, as `~/.glia` is now. A `--purge` could remove it.

## Failure handling

- TissDB's build fails (step 3): the installer stops, with the end of `~/.glia/tissdb/build.log`, and glia isn't installed. `--with-tissdb` was asked for, so a glia without it isn't what the user wanted. A `--tissdb-optional` flag could go on without it instead, with a warning.
- `glia tissdb on` fails (step 7): glia stays installed, the plugin stays off (as the plugin's installer leaves it), and the installer exits with a distinct status (3), so scripts can tell "glia installed, TissDB not" from a failed install.
- The port is taken: `glia tissdb on` asks again, and with `--yes` and no terminal there's nothing to ask. The installer should check the port itself before step 3, and stop with "Port 9876 is in use: give --tissdb-port".

## Windows

- TissDB's Makefile needs `make` and `g++`. `setup.ps1` already installs MSYS2's UCRT64 g++ and GNU Make, so `install.ps1 -WithTissdb` should say "run setup.ps1 first" when they aren't found, rather than trying Visual Studio: the Makefile has no MSVC build.
- TissDB's HTTP server has `_WIN32` code, but it hasn't been built or run on Windows in this work. The glia side has: the Windows glia's Winsock client passes its 47 checks against a TissDB server under wine. So Windows support for `-WithTissdb` depends on a TissDB build for Windows, which should be tried before the flag is offered there.
- `install.ps1` should use the generator choice added in this release, for the same reason: no CMake, or make, error output when a later attempt works.

## Tests

- `install.sh --with-tissdb --tissdb-source $CHECKOUT --tissdb-port $FREE --no-path` in a temporary `HOME`: `glia tissdb status` shows `tissdb_plugin_on = 1`, and `glia qtl` reads its tasks from TissDB.
- The same again: no second import, the records unchanged.
- Run from outside a checkout: TissDB installed, the plugin off, the message given.
- `--uninstall`: the data directory holds the records, a backup exists, no server is running.
- `install.ps1 -WithTissdb` the same way, with `pwsh` on Linux for the logic, and on Windows once TissDB builds there.

## Cost

About 120 lines in each installer (the options, three steps and the messages), the `glia tissdb restart` command (about 40 lines of C++, reusing `stopServer`, `startServer` and `writeSqlBackup`), and the tests above. The plugin's own installer, backup, restore and export are reused as they are.
