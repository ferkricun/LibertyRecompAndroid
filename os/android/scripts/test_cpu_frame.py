import unittest
from cpu_frame import parse_stat, parse_tasks, task_deltas, vmstat

def stat(tid, comm, start, user, system, minor, major):
    fields = ["0"] * 40
    fields[0] = "S"
    fields[7], fields[9] = str(minor), str(major)
    fields[11], fields[12], fields[19] = str(user), str(system), str(start)
    return f"{tid} ({comm}) " + " ".join(fields)

class CpuFrameTest(unittest.TestCase):
    def test_parse_comm_and_field_offsets(self):
        self.assertEqual(parse_stat(stat(17, "Main (X) thread", 90, 12, 6, 40, 2)),
                         (17, (90, "Main (X) thread", 18, 40, 2)))

    def test_deltas_ignore_reused_tid_and_invalid_lines(self):
        before = parse_tasks(stat(17, "A", 90, 12, 6, 40, 2) + "\n" +
                             stat(18, "B", 91, 2, 1, 5, 0) + "\nbad")
        after = parse_tasks(stat(17, "A", 90, 20, 9, 46, 4) + "\n" +
                            stat(18, "B", 99, 8, 4, 10, 1))
        self.assertEqual(task_deltas(before, after), [(11, 17, "A", 6, 2)])

    def test_vmstat_selection(self):
        self.assertEqual(vmstat("pswpin 3\npswpout 6\npgmajfault 9\nnr_free_pages 14\n"),
                         {"pswpin": 3, "pswpout": 6, "pgmajfault": 9})

if __name__ == "__main__":
    unittest.main()
