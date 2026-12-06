"""scratch.py - a private scratch folder for one run of a test or tool.

Each run gets its own folder, made on first use under the base folder and removed with everything in it when the
run ends, so two runs at the same time do not read or delete each other's files.

Base folder: $KUNZ_SCRATCH, else the system's temporary folder. Use:

    sys.path.insert(0, os.path.join(ROOT, "tools")); import scratch
    SCRATCH = scratch.make("my_check")
    ...
    scratch.keep(SCRATCH)   # e.g. for --keep: leave the folder and say where
"""
import atexit, os, shutil, sys, tempfile, time

BASE = os.environ.get("KUNZ_SCRATCH") or os.path.join(tempfile.gettempdir(), "kunz-scratch")
_kept = set()
_job = None


def tie_children():
    """Every program this run starts (games, browsers, compilers, and what they start) ends when this run
    ends, however it ends: finished, failed, or killed by a time limit. On Windows, killing a process does
    not kill what it started; a Job object closed with the process does (KILL_ON_JOB_CLOSE). Called on
    import, so every check that imports this module is covered. KUNZ_NO_JOB=1 turns it off."""
    global _job
    if _job is not None or sys.platform != "win32" or os.environ.get("KUNZ_NO_JOB"):
        return
    import ctypes
    from ctypes import wintypes
    k = ctypes.WinDLL("kernel32", use_last_error=True)
    k.CreateJobObjectW.restype = wintypes.HANDLE
    k.CreateJobObjectW.argtypes = (ctypes.c_void_p, ctypes.c_wchar_p)
    k.GetCurrentProcess.restype = wintypes.HANDLE
    k.SetInformationJobObject.argtypes = (wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD)
    k.AssignProcessToJobObject.argtypes = (wintypes.HANDLE, wintypes.HANDLE)

    class Basic(ctypes.Structure):
        _fields_ = [("PerProcessUserTimeLimit", ctypes.c_int64), ("PerJobUserTimeLimit", ctypes.c_int64),
                    ("LimitFlags", wintypes.DWORD), ("MinimumWorkingSetSize", ctypes.c_size_t),
                    ("MaximumWorkingSetSize", ctypes.c_size_t), ("ActiveProcessLimit", wintypes.DWORD),
                    ("Affinity", ctypes.c_size_t), ("PriorityClass", wintypes.DWORD), ("SchedulingClass", wintypes.DWORD)]

    class Extended(ctypes.Structure):
        _fields_ = [("Basic", Basic), ("Io", ctypes.c_uint64 * 6), ("ProcessMemoryLimit", ctypes.c_size_t),
                    ("JobMemoryLimit", ctypes.c_size_t), ("PeakProcessMemoryUsed", ctypes.c_size_t),
                    ("PeakJobMemoryUsed", ctypes.c_size_t)]
    job = k.CreateJobObjectW(None, None)
    info = Extended()
    info.Basic.LimitFlags = 0x2000 | 0x800                    # KILL_ON_JOB_CLOSE | BREAKAWAY_OK
    if job and k.SetInformationJobObject(job, 9, ctypes.byref(info), ctypes.sizeof(info)) \
            and k.AssignProcessToJobObject(job, k.GetCurrentProcess()):
        _job = job                                            # held open until this process ends


tie_children()


def _remove(path):
    for _ in range(40):                          # a browser that is closing holds its files for a moment
        if path in _kept or not os.path.exists(path): return
        shutil.rmtree(path, ignore_errors=True)
        if os.path.exists(path): time.sleep(.25)


def make(tag):
    """A new empty folder `<tag>-<random>` under BASE, removed at exit."""
    os.makedirs(BASE, exist_ok=True)
    path = tempfile.mkdtemp(prefix=tag + "-", dir=BASE)
    atexit.register(_remove, path)
    return path


def keep(path):
    """Do not remove `path` at exit; print where it is."""
    _kept.add(path)
    print("scratch kept: " + path, file=sys.stderr)
