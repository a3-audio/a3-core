# SPDX-FileCopyrightText: 2026 Raphael Eismann
# SPDX-License-Identifier: GPL-3.0-or-later
"""a3-core carries the C++ program, and a3-engine's history with it.

The program (Core, engine, window) used to live in a3-engine. Its history was
merged into this repository with hashes kept, so these checks pin what that
merge must leave behind: the history, the build entry points, the
submodules, the version count from a3-core's tag, and the licence map.
"""

import os
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

ENGINE_COMMITS = (
    "70ccc5789287ca409885f990c5758ccd02e52ce6",
    "019d4da855d51a7faef4b9d3b1cf9d9f5194a69d",
)
LIBRARY_PATH = "third_party/a3-library"
LIBRARY_URL = "https://github.com/a3-audio/a3-library.git"
# IEM is a3-library's submodule since 2026-11-28 (the code shared with StemDeck moved there).
IEM_PATH = LIBRARY_PATH + "/third_party/IEMPluginSuite"
IEM_COMMIT = "d9e0a9aac011ab1a1edfea1d5920918f159a5851"
CORE_TAG_COMMIT = "568ec01bb27426f85f31a2a5a9f89a2a8c9644f6"


def git(*args):
    return subprocess.run(("git", "-C", str(ROOT)) + args,
                          capture_output=True, text=True)


@unittest.skipUnless((ROOT / ".git").exists(),
                     "needs a git checkout (nuc-test mirrors without .git)")
class RepoCarriesTheProgramTest(unittest.TestCase):

    def test_the_engine_history_is_here(self):
        for commit in ENGINE_COMMITS:
            result = git("merge-base", "--is-ancestor", commit, "HEAD")
            self.assertEqual(result.returncode, 0, commit)

    def test_the_program_builds_from_the_root(self):
        cmake = (ROOT / "CMakeLists.txt").read_text()
        self.assertIn("add_subdirectory(src/a3-core)", cmake)
        for script in ("test.sh", "build.sh", "packaging/stage"):
            path = ROOT / script
            self.assertTrue(path.is_file(), script)
            self.assertTrue(os.access(path, os.X_OK), script + " not executable")

    def test_a3_library_and_the_beat_analyzer_are_the_only_submodules(self):
        # The beat-analyzer joined on 2026-10-31, a sibling in the a3-audio
        # organisation; the build reads only a3-library, which carries IEM.
        # The forge builder finds a submodule's repo by its URL's last element.
        modules = (ROOT / ".gitmodules").read_text()
        self.assertEqual(modules.count("path = "), 2)
        self.assertIn("path = " + LIBRARY_PATH + "\n\turl = " + LIBRARY_URL, modules)
        self.assertIn("path = a3-beat-analyzer\n\turl = ../a3-beat-analyzer.git", modules)
        self.assertEqual(git("ls-tree", "HEAD", LIBRARY_PATH).stdout.split()[:2], ["160000", "commit"])
        self.assertEqual(git("ls-tree", "HEAD", "a3-beat-analyzer").stdout.split()[:2], ["160000", "commit"])

    @unittest.skipUnless((ROOT / LIBRARY_PATH / ".git").exists(), "a3-library is not checked out")
    def test_the_library_pins_iem_at_its_known_commit(self):
        entry = subprocess.run(("git", "-C", str(ROOT / LIBRARY_PATH), "ls-tree", "HEAD", "third_party/IEMPluginSuite"),
                               capture_output=True, text=True).stdout.split()
        self.assertEqual(entry[:3], ["160000", "commit", IEM_COMMIT])

    def test_versions_count_from_a3_cores_tag(self):
        described = git("describe", "--tags", "--long", "--match", "v*", "HEAD")
        # The nearest tag is a system release (v03.0, v03.1, ...), never the
        # merged repository's own a3-engine-v03.0: versions count from releases.
        self.assertRegex(described.stdout, r"^v\d{2}\.\d+-\d+-g", described.stdout)
        tagged = git("rev-list", "-n1", "v03.0").stdout.strip()
        self.assertEqual(tagged, CORE_TAG_COMMIT)

    def test_readme_is_a3_cores_and_program_md_the_engines(self):
        self.assertTrue((ROOT / "README.md").read_text().startswith("# A³ Core"))
        # PROGRAM.md began as the engine's README at the move; it may grow since
        # (a3-core --links, 2026-10-28), so its title and first paragraph are pinned.
        engine_readme = git("show", ENGINE_COMMITS[1] + ":README.md").stdout
        head = engine_readme.split("\n\n", 2)[:2]
        self.assertEqual((ROOT / "PROGRAM.md").read_text().split("\n\n", 2)[:2], head)

    def test_dep5_covers_the_program(self):
        text = (ROOT / ".reuse/dep5").read_text()
        stanzas = [s for s in text.split("\n\n") if s.startswith("Files:")]
        files = [" ".join(s.split("Copyright:")[0].split()[1:]) for s in stanzas]

        def index_of(pattern):
            hits = [i for i, f in enumerate(files) if pattern in f.split()]
            self.assertTrue(hits, pattern)
            return hits[0]

        index_of("src/*")
        index_of("tests/engine/reference/airwindows/*")
        self.assertGreater(index_of(IEM_PATH + "/*"), index_of("tools/*.json"))


if __name__ == "__main__":
    unittest.main()
