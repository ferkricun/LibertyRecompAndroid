import unittest
from native_baseline_metrics import (parse_task_stat, parse_thread_snapshot,
                                     summarize_guest_windows, summarize_thread_cpu)


def frame(number, ns):
    return number, (ns, 0, 0, 0, 0, 0)


def stat(tid, name, start, user, system=0, minor=0, major=0):
    fields = ['S'] + ['0'] * 19
    for index, value in ((19, start), (11, user), (12, system), (7, minor), (9, major)):
        fields[index] = str(value)
    return f'{tid} ({name}) ' + ' '.join(fields)


def snapshot(*tasks, pid=10, start=100, end_start=None):
    begin = stat(pid, 'game', start, 100)
    end = stat(pid, 'game', start if end_start is None else end_start, 110)
    return parse_thread_snapshot('\n'.join(['PROCESS_BEGIN ' + begin, *tasks,
                                             'PROCESS_END ' + end]), pid)


class MetricsTests(unittest.TestCase):
    def test_cadence(self):
        data = [frame(i+1, 1_000_000_000 + i * 50_000_000) for i in range(2401)]
        result = summarize_guest_windows(data)
        self.assertEqual(result['guest_span_seconds'], 120)
        self.assertEqual(result['missing_frame_numbers'], 0)
        self.assertEqual(len(result['windows']), 2)
        for w in result['windows']:
            self.assertEqual(w['adjacent_intervals'], 1200)
            self.assertEqual(w['guest_fps_estimate'], 20)
            self.assertEqual(w['coverage_of_available_span'], 1)

    def test_dropped_and_partial(self):
        data = [frame(1, 1), frame(2, 1_000_000_001), frame(5, 61_000_000_001),
                frame(6, 61_500_000_001), frame(7, 62_000_000_001)]
        result = summarize_guest_windows(data)
        self.assertEqual(result['missing_frame_numbers'], 2)
        self.assertEqual(result['frame_number_span'], 7)
        self.assertEqual(result['windows'][0]['coverage_of_available_span'], 1/60)
        self.assertEqual(result['windows'][1]['available_span_s'], 2)
        self.assertEqual(result['windows'][1]['coverage_of_available_span'], .5)
        self.assertEqual(result['windows'][1]['guest_fps_estimate'], 2)
        self.assertEqual(summarize_guest_windows([])['windows'], [])
        self.assertEqual(summarize_guest_windows([frame(1, 10), frame(2, 9)])['nonmonotonic_adjacent_pairs'], 1)

    def test_cross_boundary(self):
        result = summarize_guest_windows([frame(1, 1), frame(2, 59_000_000_001),
                                           frame(3, 61_000_000_001), frame(4, 62_000_000_001)])
        self.assertEqual(result['windows'][0]['coverage_of_available_span'], 1)
        self.assertEqual(result['windows'][1]['coverage_of_available_span'], .5)
        self.assertEqual(result['windows'][0]['adjacent_intervals'], 2)

    def test_stat_and_snapshot(self):
        main = stat(10, 'game (with ) spaces)', 100, 1, 2, 3, 4)
        self.assertEqual(parse_task_stat(main), (10, 'game (with ) spaces)', 100, 3, 3, 4))
        self.assertIsNone(parse_task_stat('broken'))
        self.assertIsNone(snapshot(main, end_start=101))
        self.assertIsNone(snapshot(main, main))
        self.assertIsNone(snapshot(stat(11, 'worker', 120, 1)))
        self.assertIsNone(parse_thread_snapshot('UNAVAILABLE: denied', 10))
        self.assertEqual(snapshot(main, 'bad line')['skipped_lines'], 1)

    def test_thread_delta(self):
        a = snapshot(stat(10, 'game', 100, 10), stat(11, 'worker', 120, 20, minor=5),
                     stat(12, 'old', 121, 100), stat(13, 'exited', 122, 100),
                     stat(15, 'bad', 123, 100))
        b = snapshot(stat(10, 'game', 100, 15), stat(11, 'recorder', 120, 50, minor=12),
                     stat(12, 'reused', 123, 200), stat(14, 'new', 124, 150),
                     stat(15, 'bad', 123, 90))
        r = summarize_thread_cpu(a, b, 2, 100)
        self.assertEqual((r['matched_threads'], r['reused_tids'], r['missing_tids'],
                          r['new_tids'], r['backwards_counters']), (2, 1, 1, 1, 1))
        worker = r['threads'][0]
        self.assertEqual(worker['previous_name'], 'worker')
        self.assertEqual(worker['cpu_ticks'], 30)
        self.assertEqual(worker['cpu_seconds_per_wall_second'], .15)
        self.assertEqual(worker['minor_faults'], 7)
        self.assertNotIn('cpu_seconds', summarize_thread_cpu(a, b, 2, None)['threads'][0])
        self.assertNotIn('threads', summarize_thread_cpu(a, None, 2, 100))
        self.assertNotIn('threads', summarize_thread_cpu(a, b, 0, 100))


if __name__ == '__main__':
    unittest.main()
