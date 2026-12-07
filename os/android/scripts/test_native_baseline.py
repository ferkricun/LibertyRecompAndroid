"""Host-only tests for the device collector; no ADB required."""
import unittest
from native_baseline import (candidate_layers, parse_latency, select_layer,
                             summarize, summarize_audio, summarize_engine)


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

    def test_audio_timing_does_not_change_health_counts(self):
        raw = ("99.000 W audio-queue: submissions=50 callbacks=10\n"
               "101.000 W audio-queue: submissions=7 callbacks=4 max_requested=8\n"
               "102.000 W audio-mixer: callbacks=7 mean_us=4100 max_us=7000\n"
               "103.000 W audio-xma: kicks=12 max_us=600\n"
               "104.000 W audio: 3 of 10 blocks were silence (no guest frame ready), 2 queued\n")
        summary, selected = summarize_audio(raw, 100, 110)
        self.assertEqual(len(selected), 4)
        self.assertEqual(summary["reported_silent_blocks"], 3)
        self.assertEqual(summary["reported_total_blocks"], 10)
        timing = summary["timing_reports"]
        self.assertEqual(timing["queue"], [{"epoch": 101.0, "submissions": 7,
                                            "callbacks": 4, "max_requested": 8}])
        self.assertEqual(timing["mixer"][0]["max_us"], 7000)
        self.assertEqual(timing["xma"][0]["kicks"], 12)

    def test_surface_name_variants(self):
        raw = ("SurfaceView[com.libertyrecomp/.LibertyActivity](BLAST)#10\n"
               "SurfaceView - com.libertyrecomp/.LibertyActivity#11\n"
               "com.libertyrecomp/.LauncherActivity#12\n"
               "SurfaceView[other/.Game](BLAST)#13\n")
        self.assertEqual(len(candidate_layers(raw, "com.libertyrecomp")), 2)

    def test_samsung_wrapped_names(self):
        raw = ("RequestedLayerState{Background for a518743 SurfaceView[com.libertyrecomp/"
               "com.libertyrecomp.LibertyActivity]@0#356130 parentId=356128 z=-1}\n"
               "RequestedLayerState{a518743 SurfaceView[com.libertyrecomp/"
               "com.libertyrecomp.LibertyActivity]@0(BLAST)#356129 parentId=356128}\n")
        self.assertEqual(candidate_layers(raw, "com.libertyrecomp"),
                         ["a518743 SurfaceView[com.libertyrecomp/"
                          "com.libertyrecomp.LibertyActivity]@0(BLAST)#356129"])

    def test_engine_timing_is_separate_from_display(self):
        raw = ("101.0 W frame-timeline: 1:1000000000,1000,2000,3000,23000,24000 "
               "2:1050000000,1000,2000,3000,33000,34000 "
               "4:1200000000,1000,2000,3000,-1,-1\n")
        summary = summarize_engine(raw, 100, 110)
        self.assertEqual(summary["frames_logged"], 3)
        self.assertAlmostEqual(summary["guest_fps_estimate"], 20.0)
        self.assertEqual(summary["stages"]["recording"]["median_ms"], 25.0)
        self.assertNotIn("fps", summary)
        self.assertIsNone(summarize_engine("", 100, 110)["guest_fps_estimate"])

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
