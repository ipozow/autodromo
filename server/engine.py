"""Authoritative 240 Hz simulation for live races and time trials."""

import ctypes as c
from pathlib import Path

HZ = 240
DEAD_PEDALS = (0, 1, 0, 0, 0, 0, 0, 0, 0, 0)
MAX_LAP = 32 << 20
MAX_INPUTS = 36 + 24 * HZ * 3600
Commands = c.c_float * 20
Packet = c.c_char * (268 * 4)
Summary = c.c_int * 6


class Engine:
    def __init__(self, library, assets):
        self.base = bytes(Path(assets).resolve())
        self.lib = lib = c.CDLL(str(Path(library).resolve()))
        key = [c.c_char_p] + [c.c_int] * 4
        lib.ad_create.argtypes, lib.ad_create.restype = key, c.c_void_p
        lib.ad_delete.argtypes, lib.ad_delete.restype = [c.c_void_p], None
        lib.ad_step.argtypes = [c.c_void_p, c.c_int, Commands, c.c_size_t]
        lib.ad_withdraw.argtypes, lib.ad_withdraw.restype = [c.c_void_p, c.c_uint], None
        lib.ad_disconnect.argtypes, lib.ad_disconnect.restype = [c.c_void_p, c.c_uint], None
        lib.ad_packet.argtypes = [c.c_void_p, Packet, c.c_size_t, Summary, c.c_size_t]
        lib.ad_replay.argtypes = key + [c.c_char_p, c.c_size_t, c.POINTER(c.c_void_p),
                                       c.POINTER(c.c_size_t), c.POINTER(c.c_double)]
        lib.ad_replay.restype = c.c_void_p
        lib.ad_release.argtypes, lib.ad_release.restype = [c.c_void_p], None
        lib.ad_name.argtypes = [c.c_char_p, c.c_size_t]

    def valid(self, name):
        data = name.encode("utf-8")
        return bool(self.lib.ad_name(data, len(data)))

    def verify(self, key, data):
        start, size, seconds = c.c_void_p(), c.c_size_t(), c.c_double()
        owner = self.lib.ad_replay(self.base, *key, data, len(data), c.byref(start),
                                   c.byref(size), c.byref(seconds))
        if not owner:
            return None
        try:
            if not start or not 0 < size.value <= MAX_LAP or not 0 < seconds.value <= 1200:
                return None
            return seconds.value, c.string_at(start, size.value)
        finally:
            self.lib.ad_release(owner)


class Race:
    def __init__(self, engine, key):
        self.lib = engine.lib
        self.handle = self.lib.ad_create(engine.base, *key)
        if not self.handle:
            raise RuntimeError("Track load failed")
        self.packet, self.summary = Packet(), Summary()
        self.read()

    def close(self):
        if self.handle:
            self.lib.ad_delete(self.handle)
            self.handle = None

    def read(self):
        if not self.lib.ad_packet(self.handle, self.packet, len(self.packet),
                                  self.summary, len(self.summary)):
            raise RuntimeError("Incompatible native packet")

    def advance(self, steps, first, second):
        while steps > 0 and not self.summary[1]:
            count = min(steps, 2 * HZ)
            controls = Commands(*first, *second)
            if not self.lib.ad_step(self.handle, count, controls, len(controls)):
                raise RuntimeError("Invalid driver input")
            self.read()
            steps -= count

    def disconnect(self, mask):
        self.lib.ad_disconnect(self.handle, mask)
        self.read()

    def withdraw(self, seat):
        self.lib.ad_withdraw(self.handle, seat)
        self.read()
