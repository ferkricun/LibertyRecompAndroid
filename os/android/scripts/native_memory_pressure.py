"""Low-overhead Android memory pressure capture helpers (read only)."""
import re

SYSTEM_COMMAND = (
    "echo MEMINFO; cat /proc/meminfo 2>&1; "
    "echo VMSTAT; cat /proc/vmstat 2>&1; "
    "echo PSI_MEMORY; cat /proc/pressure/memory 2>&1; true"
)
MEMINFO_KEYS = ('MemTotal', 'MemAvailable', 'SwapTotal', 'SwapFree',
                'SwapCached', 'Active(anon)', 'Inactive(anon)', 'SReclaimable')
STATUS_KEYS = ('VmRSS', 'VmHWM', 'RssAnon', 'RssFile', 'RssShmem', 'VmSwap')
VMSTAT_KEYS = ('pgmajfault', 'pswpin', 'pswpout', 'pgscan_kswapd',
               'pgscan_direct', 'pgsteal_kswapd', 'pgsteal_direct',
               'workingset_refault_anon', 'workingset_refault_file')


def kib_fields(raw, keys):
    result = {}
    for line in raw.splitlines():
        m = re.fullmatch(r'([\w()]+):\s+(\d+)\s+kB\s*', line)
        if m and m[1] in keys:
            result[m[1]] = int(m[2])
    return result


def system_memory(raw):
    parts = {}
    section = None
    for line in raw.splitlines():
        if line in ('MEMINFO', 'VMSTAT', 'PSI_MEMORY'):
            section = line
            parts[section] = []
        elif section:
            parts[section].append(line)
    vmstat = {}
    for line in parts.get('VMSTAT', []):
        m = re.fullmatch(r'(\w+)\s+(\d+)', line)
        if m and m[1] in VMSTAT_KEYS:
            vmstat[m[1]] = int(m[2])
    psi = {}
    for line in parts.get('PSI_MEMORY', []):
        m = re.fullmatch(r'(some|full)\s+.*\btotal=(\d+)\s*', line)
        if m:
            psi[m[1]] = int(m[2])
    return {'meminfo_kib': kib_fields('\n'.join(parts.get('MEMINFO', [])), MEMINFO_KEYS),
            'vmstat': vmstat, 'psi_total_us': psi}


def system_deltas(before, after):
    if before is None:
        return None
    # System-wide counters are not game-specific. Missing/reset counters are
    # omitted, never represented as zero. Caller records separate timestamps.
    return {key: {k: v - before[key][k] for k, v in after[key].items()
                  if k in before[key] and v >= before[key][k]}
            for key in ('vmstat', 'psi_total_us')}


def thread_start_lines(raw):
    # Preserve exact records; do not infer a guest entry from a name or match
    # a reused TID without additional process/thread lifetime evidence.
    return [line for line in raw.splitlines()
            if re.search(r'\bthread-start .+ tid=\d+ startup=[0-9A-Fa-f]{8} '
                         r'start=[0-9A-Fa-f]{8} context=[0-9A-Fa-f]{8} ', line)]
