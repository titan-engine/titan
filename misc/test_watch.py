import io
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import watch


class WatchTests(unittest.TestCase):
    def test_inputs_and_atomic_saves(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = root / "src/game/game.c"
            source.parent.mkdir(parents=True)
            source.touch()
            before = watch.snapshot(root)
            generated = root / "build/hot/generated/game_api.h"
            generated.parent.mkdir(parents=True)
            generated.touch()
            (root / "build.ninja").touch()
            self.assertEqual(watch.snapshot(root), before)

            replacement = source.with_suffix(".tmp")
            replacement.touch()
            replacement.replace(source)
            self.assertNotEqual(watch.snapshot(root), before)
            source.unlink()
            self.assertEqual(watch.snapshot(root), {})

    def test_coalescing_failure_and_save_during_build(self):
        # Each sample is one poll. The second build fails; an unchanged
        # snapshot must not retry it. A save during the third needs a fourth.
        samples = [0, 0, 1, 2, 2, 2, 2, 3, 3, 4, 4, 4]
        builds = []

        def build():
            builds.append(scan.call_count)
            return len(builds) != 2

        with patch.object(watch, "snapshot", side_effect=samples) as scan, \
             patch.object(watch, "build", build), patch.object(watch.time, "sleep"), \
             patch.object(watch.sys, "stderr", io.StringIO()):
            with self.assertRaises(StopIteration):
                watch.watch(False)
        self.assertEqual(builds, [2, 5, 9, 11])
