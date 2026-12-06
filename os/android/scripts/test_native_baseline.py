"""Host-only tests for the device collector; no ADB required."""
import unittest
from native_baseline import (candidate_layers, parse_latency, select_layer,
                             summarize, summarize_audio)


class NativeBaselineTest(unittest.TestCase):
    def test_presentation_timestamps(self):
        samples = parse_latency("16666667\n1 1000000000 3\n1 1033333333 3\n"
                                "1 1066666666 3\n1 0 3\n1 9223372036854775807 3\n")
        self.assertEqual(len(samples), 3)
        self.assertAlmostEqual(summarize(samples)["fps"], 30.0, places=5)

    def test_audio_windows(self):
        raw = ("99.000 W audio: 9 of 10 blocks were silence (no guest frame ready), 0 queued\n"
               "101.000 W audio: 2 of 20 blocks were silence (no guest frame ready), 3 queued\n"
               "110.000 W audio: 0 of 20 blocks were silence (no guest frame ready), 7 queued\n"
               "111.000 W audio: 9 of 10 blocks were silence (no guest frame ready), 0 queued\n"
               "105.000 W unrelated message\n")
        summary, selected = summarize_audio(raw, 100, 110)
        self.assertEqual(len(selected), 2)
        self.assertEqual(summary["reported_silent_blocks"], 2)
        self.assertEqual(summary["reported_total_blocks"], 40)
        self.assertAlmostEqual(summary["reported_silence_fraction"], 0.05)

    def test_surface_name_variants(self):
        raw = ("SurfaceView[com.libertyrecomp/.LibertyActivity](BLAST)#10\n"
               "SurfaceView - com.libertyrecomp/.LibertyActivity#11\n"
               "com.libertyrecomp/.LauncherActivity#12\n"
               "SurfaceView[other/.Game](BLAST)#13\n")
        self.assertEqual(len(candidate_layers(raw, "com.libertyrecomp")), 2)

    def test_only_advancing_layer_is_selected(self):
        samples = {"a": iter(["1 100 2", "1 200 2"]),
                   "b": iter(["1 100 2", "1 100 2"])}
        self.assertEqual(select_layer(["a", "b"], lambda name: next(samples[name]),
                                      sleep=lambda _: None), "a")

    def test_no_advancing_layer_is_rejected(self):
        with self.assertRaises(ValueError):
            select_layer(["a"], lambda _: "1 100 2", sleep=lambda _: None)

    def test_no_reports_is_not_zero(self):
        summary, selected = summarize_audio("", 100, 110)
        self.assertIsNone(summary["reported_silent_blocks"])
        self.assertIsNone(summary["reported_silence_fraction"])
        self.assertEqual(selected, [])


if __name__ == "__main__":
    unittest.main()
