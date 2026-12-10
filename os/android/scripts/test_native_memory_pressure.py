import unittest
from native_memory_pressure import (kib_fields, system_memory, system_deltas,
                                    thread_start_lines, STATUS_KEYS)

class MemoryPressureTests(unittest.TestCase):
    def test_parse(self):
        raw = ('MEMINFO\nMemAvailable: 1024 kB\nSwapFree: 512 kB\n'
               'VMSTAT\npgmajfault 100\npswpin 20\npswpout 40\n'
               'PSI_MEMORY\nsome avg10=0.10 avg60=0.20 avg300=0.30 total=500\n'
               'full avg10=0.00 avg60=0.01 avg300=0.02 total=50\n')
        a = system_memory(raw)
        self.assertEqual(a['meminfo_kib'], {'MemAvailable':1024, 'SwapFree':512})
        self.assertEqual(a['vmstat']['pswpin'], 20)
        self.assertEqual(a['psi_total_us'], {'some':500, 'full':50})
        b = system_memory(raw.replace('pgmajfault 100', 'pgmajfault 105')
                          .replace('pswpin 20', 'pswpin 10').replace('total=500', 'total=550'))
        self.assertEqual(system_deltas(a,b), {'vmstat':{'pgmajfault':5,'pswpout':0},
                                             'psi_total_us':{'some':50,'full':0}})
        self.assertIsNone(system_deltas(None,b))
    def test_missing(self):
        a = system_memory('MEMINFO\nPermission denied\nVMSTAT\ncat: denied\nPSI_MEMORY\n')
        self.assertEqual(a, {'meminfo_kib':{},'vmstat':{},'psi_total_us':{}})
        self.assertEqual(system_deltas(a,a), {'vmstat':{},'psi_total_us':{}})
    def test_status(self):
        self.assertEqual(kib_fields('VmRSS: 200 kB\nVmSwap: 0 kB\nVmHWM: 2 bytes\n', STATUS_KEYS),
                         {'VmRSS':200,'VmSwap':0})
    def test_threads(self):
        row = '1796936196.336 22520 22566 W LibertyRecomp: thread-start XThread2C9DAE40 tid=22724 startup=00000000 start=821909D0 context=00000000 [00000000 00000000 00000000 00000000]'
        self.assertEqual(thread_start_lines('unrelated\n'+row+'\nthread-start invalid'), [row])

if __name__ == '__main__':
    unittest.main()
