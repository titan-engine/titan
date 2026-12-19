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
            source = root / "games/drift/game.c"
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

    def test_shared_and_private_inputs(self):
        drift = watch.snapshot(watch.ROOT)
        dungeon = watch.snapshot(watch.ROOT, "dungeon")
        for path in ("src/game/game.h", "src/input.h", "src/engine/window.c"):
            self.assertIn(watch.ROOT / path, drift)
            self.assertIn(watch.ROOT / path, dungeon)
        for path in ("games/drift/game.c", "games/drift/flight.h", "games/drift/mothership.h"):
            self.assertIn(watch.ROOT / path, drift)
            self.assertNotIn(watch.ROOT / path, dungeon)
        for path in ("games/dungeon/game.c", "games/dungeon/room.h"):
            self.assertIn(watch.ROOT / path, dungeon)
            self.assertNotIn(watch.ROOT / path, drift)

    def test_play_selection(self):
        self.assertEqual(watch.parse_args(["--play"]).game, "drift")
        self.assertEqual(watch.parse_args(["--play", "drift"]).game, "drift")
        with patch.object(watch.sys, "stderr", io.StringIO()), self.assertRaises(SystemExit):
            watch.parse_args(["--play", "fixture"])  # test-only, not a playable game

        with patch.object(watch.time, "sleep"), \
             patch.object(watch.subprocess, "call", return_value=0) as call, \
             patch.object(watch.subprocess, "Popen") as launch, patch.object(watch.sys, "stderr", io.StringIO()):
            args = watch.parse_args(["--play", "dungeon", "--seed", "42"])
            watch.watch(True, args.play, seed=args.seed, game=args.game)
            self.assertEqual(call.call_args.args[0], ["ninja", "dungeon-hot"])
            launch.assert_called_once_with(["build/dungeon/hot/titan", "--play", "--seed", "42"])

    def test_live_limits(self):
        for option, low, high in (("--audio-queue-frames", 512, 8192), ("--catch-up-ms", 10, 250)):
            for args in ([option, str(low)], ["--run", option, str(high)],
                         ["--play", option, str(low - 1)], ["--play", option, str(high + 1)]):
                with self.subTest(args=args), patch.object(watch.sys, "stderr", io.StringIO()), self.assertRaises(SystemExit):
                    watch.parse_args(args)
        with patch.object(watch.time, "sleep"), patch.object(watch, "build", return_value=True), \
             patch.object(watch.subprocess, "Popen") as launch, patch.object(watch.sys, "stderr", io.StringIO()):
            options = ["--play", "--audio-queue-frames", "8192", "--catch-up-ms", "10"]
            args = watch.parse_args(options)
            watch.watch(True, args.play, audio_queue_frames=args.audio_queue_frames, catch_up_ms=args.catch_up_ms)
            launch.assert_called_once_with(["build/hot/titan", *options])

    def test_coalescing_failure_and_save_during_build(self):
        # Each sample is one poll. The second build fails; an unchanged
        # snapshot must not retry it. A save during the third needs a fourth.
        samples = [0, 0, 1, 2, 2, 2, 2, 3, 3, 4, 4, 4]
        builds = []

        def build(game):
            self.assertEqual(game, "drift")
            builds.append(scan.call_count)
            return len(builds) != 2

        with patch.object(watch, "snapshot", side_effect=samples) as scan, \
             patch.object(watch, "build", build), patch.object(watch.time, "sleep"), \
             patch.object(watch.sys, "stderr", io.StringIO()):
            with self.assertRaises(StopIteration):
                watch.watch(False)
        self.assertEqual(builds, [2, 5, 9, 11])
