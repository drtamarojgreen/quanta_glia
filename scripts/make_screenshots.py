#!/usr/bin/env python3
"""Makes the screenshots in images/ that README.md shows.

glia runs in a tmux session of its own, on demo data in /tmp/glia-demo: example repositories,
a plan, a Taskbox, and stand-ins for docker and ssh that run their commands locally, as in
tests/bdd. The Sips and VisionLint screens need the sorrel and visionlint that make glia
builds beside it. Each screen is captured with its colors and drawn with DejaVu Sans Mono.

    make glia && python3 scripts/make_screenshots.py            # all of them
    python3 scripts/make_screenshots.py taskbox workflows        # some of them
"""
import argparse
import datetime
import os
import re
import shlex
import shutil
import subprocess
import sys
import time
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
DEMO = Path("/tmp/glia-demo")
MARK = DEMO / ".made-by-make_screenshots"
SOCKET = "glia-screenshots"
COLUMNS, ROWS = 116, 32
FONT_SIZE, CELL_HEIGHT = 16, 20
FONTS = Path("/usr/share/fonts/truetype/dejavu")
IDENTITY = {"GIT_AUTHOR_NAME": "Demo", "GIT_AUTHOR_EMAIL": "demo@example.com",
            "GIT_COMMITTER_NAME": "Demo", "GIT_COMMITTER_EMAIL": "demo@example.com", "GIT_TERMINAL_PROMPT": "0"}

# The stand-ins of tests/bdd: docker runs each command with a local directory as the container's
# home, and ssh runs git's commands against local repositories.
DOCKER = r"""#!/usr/bin/env python3
import os, shutil, subprocess, sys
args = sys.argv[1:]
home = os.environ["FAKE_HOME"]
if args[0] == "exec":
    args, cwd = args[1:], "/"
    if args[0] == "-w":
        cwd, args = args[1], args[2:]
    if args[0] != "box1":
        sys.exit("Error response from daemon: No such container: " + args[0])
    sys.exit(subprocess.run(args[1:], cwd=cwd, env=dict(os.environ, HOME=home)).returncode)
container, path = args[2].split(":", 1)
shutil.copyfile(path, args[3])
"""
SSH = """#!/bin/sh
while [ $# -gt 1 ]; do shift; done
cd "$FAKE_SSH_ROOT" && eval "exec $1"
"""

PARSER_V1 = """#include <string>
#include <vector>

// Splits a line of a log into its fields.
std::vector<std::string> split(const std::string& line, char separator) {
    std::vector<std::string> fields;
    std::string field;
    for (char c : line) {
        if (c == separator) {
            fields.push_back(field);
            field.clear();
        } else {
            field += c;
        }
    }
    fields.push_back(field);
    return fields;
}

int severity(const std::string& level) {
    if (level == "ERROR") return 3;
    if (level == "WARNING") return 2;
    return 1;
}
"""
PARSER_V2 = PARSER_V1.replace(
    "        if (c == separator) {", "        if (c == separator && !quoted) {").replace(
    "    for (char c : line) {", "    bool quoted = false;\n    for (char c : line) {\n        if (c == '\"') quoted = !quoted;").replace(
    '    if (level == "WARNING") return 2;', '    if (level == "WARNING" || level == "WARN") return 2;\n    if (level == "FATAL") return 4;')

PLAN = """# Release v1.2 Shared Plan

## Architecture
- [x] Lock-free 3-way LCS line merge engine
- [x] Per-actor presence under ~/.glia/collab/
- [ ] Multi-line live editor in the Plan panel

## Verification
- [ ] Add concurrent BDD and SDD regression suites
- [ ] Check the Taskbox timeline with overdue tasks
- [ ] Measure the qtl scan on a large repository
"""


# ---------------------------------------------------------------- drawing ---
def xterm_palette():
    colors = [(0, 0, 0), (205, 0, 0), (0, 205, 0), (205, 205, 0), (0, 0, 238), (205, 0, 205), (0, 205, 205), (229, 229, 229),
              (127, 127, 127), (255, 0, 0), (0, 255, 0), (255, 255, 0), (92, 92, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255)]
    steps = [0, 95, 135, 175, 215, 255]
    colors += [(steps[r], steps[g], steps[b]) for r in range(6) for g in range(6) for b in range(6)]
    colors += [(8 + 10 * i,) * 3 for i in range(24)]
    return colors


PALETTE = xterm_palette()
DEFAULT_FG, DEFAULT_BG = (208, 208, 208), (28, 28, 28)


def parse(line):
    """The cells of a line that tmux captured with its colors: (character, style) each."""
    cells = []
    style = {"fg": None, "bg": None, "bold": False, "dim": False, "italic": False, "under": False, "reverse": False}
    for part in re.split(r"(\x1b\[[0-9;:]*m)", line):
        if not part.startswith("\x1b["):
            cells += [(c, dict(style)) for c in part]
            continue
        codes = [int(c) if c else 0 for c in part[2:-1].replace(":", ";").split(";")] or [0]
        i = 0
        while i < len(codes):
            code = codes[i]
            if code == 0:
                style.update(fg=None, bg=None, bold=False, dim=False, italic=False, under=False, reverse=False)
            elif code in (1, 2, 3, 4, 7):
                style[{1: "bold", 2: "dim", 3: "italic", 4: "under", 7: "reverse"}[code]] = True
            elif code == 22:
                style.update(bold=False, dim=False)
            elif code in (23, 24, 27):
                style[{23: "italic", 24: "under", 27: "reverse"}[code]] = False
            elif code in (38, 48) and i + 2 < len(codes) and codes[i + 1] == 5:
                style["fg" if code == 38 else "bg"] = PALETTE[codes[i + 2]]
                i += 2
            elif code in (38, 48) and i + 4 < len(codes) and codes[i + 1] == 2:
                style["fg" if code == 38 else "bg"] = tuple(codes[i + 2:i + 5])
                i += 4
            elif code in (39, 49):
                style["fg" if code == 39 else "bg"] = None
            elif 30 <= code <= 37 or 90 <= code <= 97:
                style["fg"] = PALETTE[code - 30 if code < 90 else code - 82]
            elif 40 <= code <= 47 or 100 <= code <= 107:
                style["bg"] = PALETTE[code - 40 if code < 100 else code - 92]
            i += 1
    return cells


def draw_block(draw, char, box, color):
    """Box-drawing and block characters, drawn to fill their cell as a terminal does."""
    x0, y0, x1, y1 = box
    mx, my = (x0 + x1) // 2, (y0 + y1) // 2
    thin, heavy = 1, 3
    if char == "█":
        draw.rectangle(box, fill=color)
    elif char == "▌":
        draw.rectangle((x0, y0, mx - 1, y1), fill=color)
    elif char == "▐":
        draw.rectangle((mx, y0, x1, y1), fill=color)
    elif char == "▍":
        draw.rectangle((x0, y0, x0 + (x1 - x0) * 3 // 8, y1), fill=color)
    elif char == "▏":
        draw.rectangle((x0, y0, x0 + 1, y1), fill=color)
    elif char == "▕":
        draw.rectangle((x1 - 1, y0, x1, y1), fill=color)
    elif char in "░▒▓":
        every = {"░": 4, "▒": 2, "▓": 1}[char]
        for y in range(y0, y1 + 1):
            for x in range(x0 + (y % 2), x1 + 1, 2 if every != 1 else 1):
                if every != 4 or (x + y) % 4 == 0:
                    draw.point((x, y), fill=color)
    else:
        width = heavy if char in "┃━╋" else thin
        left, right = char in "─━┼╋┴┬┤┐┘", char in "─━┼╋┴┬├┌└"
        up, down = char in "│┃┼╋┴├┤└┘", char in "│┃┼╋┬├┤┌┐"
        half = width // 2
        if left:
            draw.rectangle((x0, my - half, mx, my - half + width - 1), fill=color)
        if right:
            draw.rectangle((mx, my - half, x1, my - half + width - 1), fill=color)
        if up:
            draw.rectangle((mx - half, y0, mx - half + width - 1, my), fill=color)
        if down:
            draw.rectangle((mx - half, my, mx - half + width - 1, y1), fill=color)


BLOCKS = "─━│┃┌┐└┘├┤┬┴┼╋█▌▐▍▏▕░▒▓"


def render(lines, path, cursor=None):
    """Draws the captured rows, with the cursor as a block where the terminal shows one."""
    fonts = {(b, i): ImageFont.truetype(str(FONTS / name), FONT_SIZE) for (b, i), name in {
        (False, False): "DejaVuSansMono.ttf", (True, False): "DejaVuSansMono-Bold.ttf",
        (False, True): "DejaVuSansMono-Oblique.ttf", (True, True): "DejaVuSansMono-BoldOblique.ttf"}.items()}
    width = round(fonts[(False, False)].getlength("M"))
    image = Image.new("RGB", (COLUMNS * width, ROWS * CELL_HEIGHT), DEFAULT_BG)
    draw = ImageDraw.Draw(image)
    for row, line in enumerate(lines[:ROWS]):
        for column, (char, style) in enumerate(parse(line)[:COLUMNS]):
            fg, bg = style["fg"] or DEFAULT_FG, style["bg"] or DEFAULT_BG
            if style["reverse"] != (cursor == (column, row)):
                fg, bg = bg, fg
            if style["dim"]:
                fg = tuple((f * 6 + b * 4) // 10 for f, b in zip(fg, bg))
            x, y = column * width, row * CELL_HEIGHT
            box = (x, y, x + width - 1, y + CELL_HEIGHT - 1)
            draw.rectangle(box, fill=bg)
            if char in BLOCKS:
                draw_block(draw, char, box, fg)
            elif char != " ":
                draw.text((x, y + 1), char, font=fonts[(style["bold"], style["italic"])], fill=fg)
            if style["under"]:
                draw.line((x, y + CELL_HEIGHT - 3, x + width - 1, y + CELL_HEIGHT - 3), fill=fg)
    image.save(path, optimize=True)


# ---------------------------------------------------------------- driving ---
class Glia:
    """glia status in a tmux session of its own, driven by keys, typed lines and the mouse."""

    def __init__(self, demo, name="shot", columns=COLUMNS, rows=ROWS):
        self.demo, self.name = demo, name
        (demo.work / "state.json").unlink(missing_ok=True)   # each screenshot starts as glia does
        command = "cd {} && exec env -i {} {} status".format(
            shlex.quote(str(demo.work)), " ".join(shlex.quote(f"{k}={v}") for k, v in demo.env.items()), shlex.quote(demo.glia))
        self.tmux("kill-session", "-t", name, check=False)
        self.tmux("new-session", "-d", "-s", name, "-x", str(columns), "-y", str(rows), command)
        self.wait(" Monitor ")
        self.wait("Health 100%")  # measured after the first frame, and in the status bar of every page

    def tmux(self, *args, check=True):
        return subprocess.run(["tmux", "-L", SOCKET, "-f", str(self.demo.root / "tmux.conf"), *args],
                              check=check, capture_output=True, text=True).stdout

    def screen(self):
        return self.tmux("capture-pane", "-p", "-t", self.name).split("\n")

    def wait(self, text, timeout=20):
        end = time.time() + timeout
        while time.time() < end:
            if any(text in row for row in self.screen()):
                return
            time.sleep(0.1)
        raise RuntimeError(f"{text!r} is not on the screen:\n" + "\n".join(self.screen()))

    def keys(self, *keys):
        self.tmux("send-keys", "-t", self.name, *keys)
        time.sleep(0.25)

    def type(self, text):
        self.tmux("send-keys", "-t", self.name, "-l", text)
        time.sleep(0.15)

    def enter(self, line):
        self.type(line)
        self.keys("Enter")

    def find(self, text, last=False):
        for row, line in enumerate(self.screen()):
            if text in line:
                return row, (line.rindex(text) if last else line.index(text))
        raise RuntimeError(f"{text!r} is not on the screen")

    def mouse(self, button, row, column, release=True):
        self.type(f"\x1b[<{button};{column + 1};{row + 1}M")
        if release:
            self.type(f"\x1b[<{button};{column + 1};{row + 1}m")

    def shoot(self, name):
        time.sleep(0.6)
        lines = self.tmux("capture-pane", "-p", "-e", "-t", self.name).split("\n")
        x, y, shown = self.tmux("display-message", "-p", "-t", self.name, "#{cursor_x} #{cursor_y} #{cursor_flag}").split()
        render(lines, ROOT / "images" / f"{name}.png", (int(x), int(y)) if shown == "1" else None)
        print("made images/%s.png" % name)

    def close(self):
        self.tmux("kill-session", "-t", self.name, check=False)


class Demo:
    """The demo data, and the environment glia runs in."""

    def __init__(self, glia):
        if DEMO.exists():
            if not MARK.exists():
                sys.exit(f"{DEMO} exists and wasn't made by this script. Move it away first.")
            shutil.rmtree(DEMO)
        self.root, self.glia = DEMO, str(Path(glia).resolve())
        self.home, self.work, self.inside = DEMO / "home", DEMO / "work", DEMO / "inside"
        self.glia_home = self.home / ".glia"
        for folder in (self.glia_home, self.work, self.inside, DEMO / "bin", DEMO / "srv", DEMO / "tmp"):
            folder.mkdir(parents=True)
        MARK.write_text("")
        (DEMO / "tmux.conf").write_text("set -g status off\nset -g default-terminal xterm-256color\nset -g escape-time 10\n")
        shutil.copy(ROOT / "data" / "rules.xml", self.glia_home / "rules.xml")
        for name, text in (("docker", DOCKER), ("ssh", SSH)):
            (DEMO / "bin" / name).write_text(text)
            (DEMO / "bin" / name).chmod(0o755)
        self.env = {"HOME": str(self.home), "GLIA_HOME": str(self.glia_home), "TERM": "xterm-256color", "LANG": "C.UTF-8",
                    "LC_ALL": "C.UTF-8", "GLIA_LANG": "en",
                    "PATH": f"{DEMO / 'bin'}{os.pathsep}{os.environ['PATH']}", "FAKE_HOME": str(self.inside),
                    "FAKE_SSH_ROOT": str(DEMO / "srv"), "TMPDIR": str(DEMO / "tmp"), **IDENTITY}
        if "TZ" in os.environ:  # the times of the demo are in the same zone as glia's
            self.env["TZ"] = os.environ["TZ"]

    def git(self, cwd, *args):
        return subprocess.run(["git", *args], cwd=str(cwd), check=True, capture_output=True, text=True,
                              env=dict(os.environ, **IDENTITY)).stdout.strip()

    def commit(self, repo, name, text, message):
        (repo / name).parent.mkdir(parents=True, exist_ok=True)
        (repo / name).write_text(text)
        self.git(repo, "add", name)
        self.git(repo, "commit", "-q", "-m", message)

    def run(self, *args, stdin=""):
        """glia itself, as a script or an agent runs it."""
        return subprocess.run([self.glia, *args], cwd=str(self.work), input=stdin, capture_output=True, text=True,
                              env=self.env, check=False)

    def script(self, *lines):
        """Lines typed into glia's dashboard without a terminal, then leaving it."""
        self.run("status", stdin="".join(line + "\n" for line in lines) + "q\nq\nq\n")

    def plan(self):
        shutil.rmtree(self.glia_home / "collab", ignore_errors=True)
        (self.glia_home / "workflow").mkdir(parents=True, exist_ok=True)
        (self.glia_home / "workflow" / "workflow.md").write_text(PLAN)

    def container(self):
        """The remote, and the container with proj cloned, changed and set up in the Container page."""
        remote = DEMO / "srv" / "org" / "proj.git"
        remote.mkdir(parents=True)
        self.git(remote, "init", "-q", "--bare", "-b", "main")
        seed = DEMO / "seed"
        self.git(DEMO, "clone", "-q", str(remote), "seed")
        self.git(seed, "checkout", "-q", "-b", "main")
        self.commit(seed, "src/parser.cpp", PARSER_V1, "Parse log lines")
        for name in ("README.md", "notes.md", "old_notes.md"):
            self.commit(seed, name, f"# {name}\n\nFirst version.\n", f"Add {name}")
        self.git(seed, "push", "-q", "origin", "main")
        sha = self.git(seed, "rev-parse", "HEAD")
        self.git(self.inside, "clone", "-q", str(remote), "proj")
        proj = self.inside / "proj"
        self.git(proj, "checkout", "-q", "--detach", sha)
        self.git(proj, "remote", "set-url", "origin", "https://example.com/org/proj.git")
        (proj / "src" / "parser.cpp").write_text(PARSER_V2)
        (proj / "notes.md").write_text("# notes.md\n\nSecond version, with the release notes.\n")
        (proj / "old_notes.md").unlink()
        (proj / "CHANGES.md").write_text("# Changes\n\n- Quoted fields.\n")
        (self.work / "glia_container.yaml").write_text(
            f'container_id: "box1"\nrepository_url: "https://example.com/org/proj.git"\ncommit_hash: "{sha}"\ncopy_path: ""\n')
        (self.work / "src").mkdir(exist_ok=True)
        (self.work / "src" / "parser_v1.cpp").write_text(PARSER_V1)
        (self.work / "src" / "parser_v2.cpp").write_text(PARSER_V2)

    def workspace(self):
        """Three repositories in workspace/: up to date, ahead with changes, and behind."""
        for name in ("quanta_ethos", "quanta_tissu", "quanta_synapse"):
            remote = DEMO / "remotes" / f"{name}.git"
            remote.mkdir(parents=True)
            self.git(remote, "init", "-q", "--bare", "-b", "main")
            clone = self.work / "workspace" / name
            self.git(DEMO, "clone", "-q", str(remote), str(clone))
            self.git(clone, "checkout", "-q", "-b", "main")
            self.commit(clone, "README.md", f"# {name}\n", "Start")
            self.git(clone, "push", "-q", "-u", "origin", "main")
        tissu = self.work / "workspace" / "quanta_tissu"
        self.git(tissu, "checkout", "-q", "-b", "feature/timeline")
        self.git(tissu, "push", "-q", "-u", "origin", "feature/timeline")
        self.commit(tissu, "timeline.md", "Timeline\n", "Draw the timeline")
        (tissu / "README.md").write_text("# quanta_tissu\n\nChanged locally.\n")
        other = DEMO / "other_synapse"
        self.git(DEMO, "clone", "-q", str(DEMO / "remotes" / "quanta_synapse.git"), str(other))
        self.commit(other, "CHANGES.md", "A change from elsewhere\n", "Upstream change")
        self.git(other, "push", "-q")
        self.git(self.work / "workspace" / "quanta_synapse", "fetch", "-q")

    def taskbox(self):
        """The tasks of a feature, from its workflow template: one done, one late, one now and two later."""
        self.script("Z", "tpl:feature", "totaskbox:req", "totaskbox:des", "totaskbox:test:1", "q", "J", "unit:hours")
        hour = datetime.datetime.now().replace(minute=0, second=0, microsecond=0)
        late = datetime.datetime.now().minute < 20  # so that the late task is at least 20 minutes late
        starts = [hour - datetime.timedelta(hours=3 if late else 2), hour - datetime.timedelta(hours=2 if late else 1), hour,
                  hour + datetime.timedelta(hours=2), hour + datetime.timedelta(hours=3)]
        lengths = ["1h", "1h30m" if late else "45m", "2h", "1h", "2h"]
        lines = ["J"]
        for number, (start, length) in enumerate(zip(starts, lengths), 1):
            lines += [f"at:{number}:{start:%Y-%m-%d %H:%M}", f"len:{number}:{length}"]
        lines += ["done:1", "sel:3"]
        self.script(*lines)


    def sips(self):
        """A ledger of three completed sips."""
        done = (("parser_fields_sip", "A line is split into its fields", 4, "2m 10s", 130),
                ("parser_quotes_sip", "A separator inside quotes is kept", 9, "4m 32s", 272),
                ("parser_levels_sip", "WARN and FATAL have a severity", 15, "1m 48s", 108))
        text = "# Checkouts\n"
        for name, what, minute, took, seconds in done:
            text += (f"\n- Artifacts: src/parser.cpp\n- Completed: 2026-12-28T09:{minute:02}:00Z\n"
                     f"- Duration: {took}\n- Measurement: sip_duration_seconds = {seconds}, test_exit_code = 0\n"
                     f"- Notes: {what}\n- Observation: {name} = 1\n")
        (self.work / "sorrel_checkouts.md").write_text(text)

    def build_log(self):
        (self.work / "build.log").write_text(
            "g++ -std=c++17 -c src/parser.cpp\n"
            "src/parser.cpp:14:18: error: 'quoted' was not declared in this scope\n"
            "src/parser.cpp:22:9: warning: unused variable 'level' [-Wunused-variable]\n"
            "make: *** [Makefile:8: parser.o] Error 1\n")

    def mirror(self):
        """A directory that git doesn't track, and the repository to update from it."""
        source, local = self.work / "download", self.work / "local"
        local.mkdir()
        self.git(local, "init", "-q", "-b", "main")
        for name, text in (("src/parser.cpp", PARSER_V1), ("notes.md", "Notes\n"), (".gitignore", "bin/\n")):
            self.commit(local, name, text, f"Add {name}")
        for name, text in (("src/parser.cpp", PARSER_V2), ("CHANGES.md", "Quoted fields\n"), (".gitignore", "bin/\n"), ("bin/parser", "built\n")):
            (source / name).parent.mkdir(parents=True, exist_ok=True)
            (source / name).write_text(text)


# ------------------------------------------------------------ screenshots ---
def planning(demo):
    demo.plan()
    g = Glia(demo)
    g.enter("0")
    g.wait("Shared Planning Editor")
    g.enter("set:6:- [x] Multi-line live editor in the Plan panel")
    demo.run("plan", "append", "--actor=claude-agent", "--note=adding benchmarks", "--text=- [ ] Run latency benchmark on 500-line plans")
    demo.run("plan", "cursor", "--line=12", "--actor=claude-agent", "--note=adding benchmarks")
    g.wait("claude-agent")
    g.enter("i")
    g.wait("EDITING")
    g.shoot("planning")
    g.close()


def planning_conflict(demo):
    demo.plan()
    g = Glia(demo)
    g.enter("0")
    g.wait("Shared Planning Editor")
    g.enter("a")                                            # live sync off, so the edit isn't saved yet
    g.wait("Live: off")
    g.enter("set:6:- [x] Multi-line live editor with undo and redo")
    demo.run("plan", "edit", "--line=6", "--actor=claude-agent", "--text=- [x] Multi-line live editor with presence badges")
    g.enter("r")
    g.wait("Keep Human")
    g.shoot("planning-conflict")
    g.close()


def plan_to_taskbox(demo):
    demo.plan()
    g = Glia(demo)
    g.enter("0")
    g.wait("Shared Planning Editor")
    first, column = g.find("Add concurrent BDD")
    last, end = g.find("Measure the qtl scan")
    g.mouse(0, first, column, release=False)
    g.type(f"\x1b[<32;{end + 10};{last + 1}M")
    g.type(f"\x1b[<0;{end + len('Measure the qtl scan on a large repository') + 1};{last + 1}m")
    g.wait("3 lines")
    g.mouse(2, first + 1, column + 4)
    g.wait("Add Each Line")
    g.shoot("plan-to-taskbox")
    g.close()


def container(demo):
    g = Glia(demo)
    g.enter("C")
    g.wait("Container Workspace")
    g.enter("W")
    g.enter("A")
    g.wait("Archive finished")
    g.shoot("container")
    g.close()


def diff(demo):
    g = Glia(demo)
    g.enter("9")
    g.wait("Side-by-Side Diff Viewer")
    g.enter("[")
    g.enter("]")
    # Enter on the left file goes on to the right one, where typing replaces it.
    g.enter("<")
    g.enter("src/parser_v1.cpp")
    g.enter("src/parser_v2.cpp")
    g.wait("parser_v2.cpp")
    g.shoot("diff")
    g.close()


def diff_host(demo):
    g = Glia(demo)
    g.enter("9")
    g.wait("Side-by-Side Diff Viewer")
    g.enter("[")
    g.enter("<")
    g.enter("src/parser_v1.cpp")
    g.enter("proj/src/parser.cpp")
    g.wait("Container")
    g.wait("quoted")
    g.shoot("diff-host")
    g.close()


def push(demo):
    g = Glia(demo)
    g.enter("C")
    g.wait("Container Workspace")
    g.enter("U")
    g.wait("of 4 files")                                    # the dialog, once origin is fetched
    row, column = g.find("notes.md", last=True)
    g.mouse(0, row, column)
    g.wait("3 of 4 files")
    g.shoot("push")
    g.close()


def workspace(demo):
    g = Glia(demo)
    g.enter("2")
    g.wait("quanta_synapse")
    g.shoot("workspace")
    g.close()


def sips(demo):
    demo.sips()
    tasks = demo.glia_home / "workflow" / "taskbox.tasks"
    aside = tasks.with_suffix(".aside")
    tasks.replace(aside)                                    # so that its late task doesn't fill the status bar
    g = Glia(demo)
    g.enter("$")
    g.wait("parser_quotes_sip")
    g.enter("sip:2")
    g.shoot("sips")
    g.close()
    aside.replace(tasks)


def visionlint(demo):
    demo.build_log()
    g = Glia(demo)
    g.enter("@")
    g.wait("VisionLint Results")
    g.enter("l")
    g.wait("VisionLint log file")
    g.enter("build.log")
    g.wait("VisionLint finished")
    g.shoot("visionlint")
    g.close()


def update_local(demo):
    demo.mirror()
    g = Glia(demo)
    g.enter("2")
    g.wait("quanta_synapse")
    g.enter("U")
    g.wait("Update Local: source directory")
    g.keys("C-u")
    g.enter("download")
    g.wait("Update Local: local directory")
    g.keys("C-u")
    g.enter("local")
    g.wait("CHANGES.md")
    g.shoot("update-local")
    g.keys("Escape")
    g.close()


def palette(demo):
    g = Glia(demo)
    g.enter("P")
    g.wait("Palette")
    g.enter("workspace")
    g.wait("workspace-status")
    g.shoot("palette")
    g.close()


def light_theme(demo):
    g = Glia(demo)
    g.enter("theme:light")
    g.enter("C")
    g.wait("Container Workspace")
    g.enter("1")
    g.keys("C-u")
    g.type("box1-staging")
    time.sleep(0.5)
    g.shoot("light-theme")
    g.keys("Escape")
    g.close()


def taskbox(demo):
    g = Glia(demo)
    g.enter("J")
    g.wait("Timeline")
    g.enter("sel:3")                                        # the task of the current hour
    g.wait("is over its time")
    g.shoot("taskbox")
    g.close()


def workflows(demo):
    g = Glia(demo)
    g.enter("Z")
    g.enter("tpl:feature")
    g.wait("Workflow Template: feature")
    g.enter("tsk:2:0")
    g.shoot("workflows")
    g.close()


SHOTS = {"planning": planning, "planning-conflict": planning_conflict, "plan-to-taskbox": plan_to_taskbox,
         "container": container, "diff": diff, "diff-host": diff_host, "push": push, "workspace": workspace,
         "sips": sips, "visionlint": visionlint, "update-local": update_local,
         "palette": palette, "light-theme": light_theme, "taskbox": taskbox, "workflows": workflows}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("names", nargs="*", help="the screenshots to make, or all of them: " + ", ".join(SHOTS))
    parser.add_argument("--glia", default=str(ROOT / "glia"), help="the glia binary (default: ./glia)")
    args = parser.parse_args()
    unknown = [name for name in args.names if name not in SHOTS]
    if unknown:
        sys.exit("No such screenshot: " + ", ".join(unknown) + ". There are: " + ", ".join(SHOTS))
    if not Path(args.glia).is_file():
        sys.exit(f"No glia binary at {args.glia}: run make glia first.")
    if not shutil.which("tmux"):
        sys.exit("tmux is needed to run glia in a terminal.")
    demo = Demo(args.glia)
    demo.container()
    demo.workspace()
    demo.taskbox()
    try:
        for name in args.names or SHOTS:
            SHOTS[name](demo)
    finally:
        subprocess.run(["tmux", "-L", SOCKET, "kill-server"], capture_output=True)
        shutil.rmtree(DEMO, ignore_errors=True)


if __name__ == "__main__":
    main()
