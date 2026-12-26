"""The few D3D11 calls test.py needs, through the interfaces' tables (no program to build)."""
import ctypes as C
import struct

import numpy as np

FLOAT4, FLOAT1 = 2, 41  # DXGI_FORMAT_R32G32B32A32_FLOAT, R32_FLOAT
SRV, RTV, CB = 8, 32, 4  # D3D11_BIND_*


def call(this, index, *arguments):
    """Method `index` of a COM object; its result (nothing meaningful for a void method)."""
    table = C.cast(this, C.POINTER(C.POINTER(C.c_void_p)))[0]
    kinds = [C.c_uint32 if isinstance(a, int) else C.c_void_p for a in arguments]
    return C.WINFUNCTYPE(C.c_int32, C.c_void_p, *kinds)(table[index])(this, *arguments)


class Device:
    def __init__(self):
        self.device, self.context, self.made = C.c_void_p(), C.c_void_p(), []
        level = C.c_uint32(0xB000)
        result = C.WinDLL('d3d11').D3D11CreateDevice(None, 1, None, 0, C.byref(level), 1, 7, C.byref(self.device), None, C.byref(self.context))
        assert result == 0, f'no D3D11 device ({result & 0xFFFFFFFF:08X})'

    def make(self, index, *arguments):
        out = C.c_void_p()
        result = call(self.device, index, *arguments, C.byref(out))
        assert result == 0, f'device method {index}: {result & 0xFFFFFFFF:08X}'
        self.made.append(out)
        return out

    def release_from(self, mark):
        call(self.context, 110)  # ClearState
        for thing in self.made[mark:]:
            call(thing, 2)
        del self.made[mark:]

    def buffer(self, data):
        data = bytes(data) + bytes(-len(data) % 16)
        return self.make(3, struct.pack('6I', len(data), 0, CB, 0, 0, 0), C.byref((C.c_void_p * 2)(C.cast(C.c_char_p(data), C.c_void_p), 0)))

    def texture(self, levels, format_=FLOAT4):
        """A view of a texture; `levels`: an array (h, w, channels) a level."""
        levels = [np.ascontiguousarray(level, np.float32) for level in levels]
        height, width = levels[0].shape[:2]
        entries = (C.c_uint64 * (2 * len(levels)))()
        for at, level in enumerate(levels):
            entries[2 * at], entries[2 * at + 1] = level.ctypes.data, level.strides[0]
        return self.view(self.make(5, struct.pack('11I', width, height, len(levels), 1, format_, 1, 0, 0, SRV, 0, 0), C.byref(entries)))

    def target(self, width, height, samples=1):
        """Texture, its view, its target view."""
        texture = self.make(5, struct.pack('11I', width, height, 1, 1, FLOAT4, samples, 0, 0, SRV | RTV, 0, 0), None)
        return texture, self.view(texture), self.make(9, texture, None)

    def view(self, texture):
        return self.make(7, texture, None)

    def sampler(self, linear=False, wrap=False, compare=False):
        address = 1 if wrap else 3
        return self.make(23, struct.pack('4IfII4fff', (0x80 if compare else 0) | (0x15 if linear else 0), address, address, address,
                                         0.0, 1, 4 if compare else 1, 0, 0, 0, 0, 0.0, 1000.0))

    def pixel_shader(self, code):
        return self.make(15, code, C.c_void_p(len(code)), None)

    def vertex_shader(self, code):
        return self.make(12, code, C.c_void_p(len(code)), None)

    def draw(self, vertex, pixel, target, width, height, slots):
        """A full-screen triangle; `slots`: {'t' / 's' / 'b': {slot: object}}."""
        call(self.context, 110)
        call(self.context, 44, 1, struct.pack('6f', 0, 0, width, height, 0, 1))
        call(self.context, 24, 4)
        call(self.context, 11, vertex, None, 0)
        call(self.context, 9, pixel, None, 0)
        for kind, method in (('t', 8), ('s', 10), ('b', 16)):
            for slot, thing in slots.get(kind, {}).items():
                call(self.context, method, slot, 1, C.byref(thing))
        call(self.context, 33, 1, C.byref(target), None)
        call(self.context, 13, 3, 0)

    def read(self, texture, width, height):
        staging = self.make(5, struct.pack('11I', width, height, 1, 1, FLOAT4, 1, 0, 3, 0, 0x20000, 0), None)
        call(self.context, 47, staging, texture)
        mapped = (C.c_uint64 * 2)()
        assert call(self.context, 14, staging, 0, 1, 0, C.byref(mapped)) == 0, 'Map failed'
        pitch = mapped[1] & 0xFFFFFFFF
        texels = np.frombuffer(C.string_at(mapped[0], pitch * height), np.float32).reshape(height, pitch // 4)[:, :width * 4]
        call(self.context, 15, staging, 0)
        return texels.reshape(height, width, 4).astype(np.float64)

    def removed(self):
        return call(self.device, 39) != 0
