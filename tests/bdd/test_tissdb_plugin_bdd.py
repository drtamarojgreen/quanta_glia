"""BDD scenarios for the TissDB plugin: File > Plugins and glia tissdb.

The scenarios that install TissDB build it from the quanta_tissu checkout in TISSDB_SOURCE. A
server built there before (tissdb/build/tissdb) is used, as make then finds it up to date.
"""
import os
import shutil
import socket
from pathlib import Path

import pytest

from bdd_support import glia, home, needs_glia
from test_configurations_and_macros_bdd import eventually, menu, quiet
from test_mouse_bdd import open_terminal

pytestmark = needs_glia

TISSU = os.environ.get("TISSDB_SOURCE")
needs_tissu = pytest.mark.skipif(not TISSU, reason="set TISSDB_SOURCE to a quanta_tissu checkout to install TissDB")
BUILD_SECONDS = 240


def shows(t, text):
    return any(text in row for row in t.screen())


def settings(home):
    path = home / ".glia" / "tissdb" / "tissdb.conf"
    if not path.exists():
        return {}
    return dict(line.split("=", 1) for line in path.read_text().splitlines() if "=" in line and not line.startswith("#"))


def backups(home):
    return sorted((home / ".glia" / "tissdb" / "backups").glob("*.sql"))


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


@pytest.fixture
def data(home):
    (home / "data" / "qtl.xml").write_text("<tasks/>\n")
    (home / "data" / "locales").mkdir()
    (home / "data" / "locales" / "es.inc").write_text('{"Work", "Trabajo"},\n', encoding="utf-8")
    yield home / "data"
    if settings(home).get("state") == "on":
        glia(home, "tissdb", "off", "--yes", timeout=120)


def prebuilt(home):
    server = Path(TISSU) / "tissdb" / "build" / "tissdb"
    if server.exists():
        build = home / ".glia" / "tissdb" / "build"
        build.mkdir(parents=True, exist_ok=True)
        shutil.copy2(server, build / "tissdb")
        os.utime(build / "tissdb")


# ------------------------------------------------------------------ the page ---
def test_the_plugins_page_lists_tissdb_as_built_in(open_terminal, home):
    t = open_terminal(columns=140)
    menu(t, "U", "[ ] tissdb")
    assert shows(t, "Keep the data directory in a TissDB database.")
    assert shows(t, "Off. Not installed")
    assert shows(t, "No plugins are installed")


def test_turning_it_on_lists_the_steps_first_and_cancel_installs_nothing(open_terminal, home):
    t = open_terminal(rows=50, columns=140)
    menu(t, "U", "[ ] tissdb")
    t.send("x")
    t.wait("[x] tissdb")
    t.send("y")
    t.wait("Install TissDB")
    for step in ("1. Get the TissDB source", "2. Build the TissDB server", "4. Read the data directory's files, and glia's own",
                 "5. Write a first SQL backup", "6. Turn the plugin on"):
        assert shows(t, step), step
    t.send("c")
    quiet(t, 1)
    assert settings(home) == {}


def test_the_source_is_local_or_the_repository(open_terminal, home):
    t = open_terminal(rows=50, columns=140)
    menu(t, "U", "[ ] tissdb")
    t.send("x")
    t.send("y")
    t.wait("Install TissDB")
    t.send("y")
    t.wait("TissDB: Source")
    assert shows(t, "Local") and shows(t, "Repository")
    assert shows(t, "github.com/drtamarojgreen/quanta_tissu")


# --------------------------------------------------------------- the command ---
def test_status_without_an_installation(home):
    r = glia(home, "tissdb")
    assert "tissdb_plugin_on = 0" in r.stdout
    assert "tissdb_installed = 0" in r.stdout
    assert "tissdb_port = 9876" in r.stdout


def test_a_directory_that_isnt_a_checkout_is_asked_again(data, home):
    r = glia(home, "tissdb", "on", "--source=local", f"--path={home}", "--yes")
    assert "That isn't a quanta_tissu checkout" in r.stdout
    assert "Nothing was changed" in r.stdout
    assert settings(home) == {}


@needs_tissu
def test_a_port_in_use_is_asked_again(data, home):
    with socket.socket() as taken:
        taken.bind(("127.0.0.1", 0))
        taken.listen()
        port = taken.getsockname()[1]
        # y to the overview, and then the end of the input when the port is asked again
        r = glia(home, "tissdb", "on", "--source=local", f"--path={TISSU}", f"--port={port}", stdin="y\n")
    assert f"Something already listens on port {port}" in r.stdout
    assert settings(home) == {}


@needs_tissu
def test_on_off_and_on_again_from_the_plugins_page(open_terminal, data, home):
    prebuilt(home)
    port = free_port()
    t = open_terminal(rows=50, columns=140)
    menu(t, "U", "[ ] tissdb")
    t.send("x")
    t.send("y")
    t.wait("Install TissDB")
    t.send("y")
    t.wait("TissDB: Source")
    t.send("l")
    t.wait("TissDB: Local source")
    t.send(TISSU + "\r")
    t.wait("TissDB: Port")
    t.send(f"{port}\r")
    t.wait("y Install")                      # the paths in the question wrap
    assert shows(t, f"port {port}")
    t.send("y")
    t.wait("TissDB Installed", timeout=BUILD_SECONDS)
    assert shows(t, "2 files as 4 records in 3 tables")
    t.send("n")
    assert settings(home)["state"] == "on" and settings(home)["port"] == str(port)
    status = glia(home, "tissdb", "status").stdout
    assert "tissdb_files = 2" in status and "tissdb_records = 4" in status

    menu(t, "U", "[x] tissdb")
    assert shows(t, "On: ")
    t.send("x")
    t.send("y")
    t.wait("TissDB: Turn Off")
    t.send("y")
    t.wait("TissDB Off", timeout=60)
    t.send("n")
    assert settings(home)["state"] == "off"
    assert len(backups(home)) == 2
    assert (data / "locales" / "es.inc").read_text(encoding="utf-8") == '{"Work", "Trabajo"},\n'

    menu(t, "U", "[ ] tissdb")
    t.send("x")
    t.send("y")
    t.wait("Restore Backup")
    assert shows(t, "New Installation")
    t.send("r")
    t.wait("TissDB: Restore")
    t.send("1")
    t.wait("TissDB Restored", timeout=60)
    t.send("n")
    eventually(lambda: settings(home).get("state") == "on", t)
