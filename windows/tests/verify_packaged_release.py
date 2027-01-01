"""Verify the native setup installer's embedded payload against a reference payload.

The shipped product is the setup installer only; there is no portable ZIP. The
reference argument is the TRL payload artifact produced by
``package_payload.py payload`` for the same staged bundle (TRL2 on x64, TRLA on
arm64). The installer must embed a byte-identical copy of that payload resource.
"""
import ctypes
from ctypes import wintypes
import hashlib
from pathlib import Path
import sys

RT_RCDATA = 10
PAYLOAD_RESOURCE = 201


def read_embedded_payload(setup):
    def make_int_resource(value):
        return ctypes.cast(ctypes.c_void_p(value), wintypes.LPCWSTR)

    kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel32.LoadLibraryExW.restype = wintypes.HMODULE
    kernel32.LoadLibraryExW.argtypes = [wintypes.LPCWSTR, wintypes.HANDLE, wintypes.DWORD]
    kernel32.FindResourceW.restype = wintypes.HRSRC
    kernel32.FindResourceW.argtypes = [wintypes.HMODULE, wintypes.LPCWSTR, wintypes.LPCWSTR]
    kernel32.SizeofResource.restype = wintypes.DWORD
    kernel32.SizeofResource.argtypes = [wintypes.HMODULE, wintypes.HRSRC]
    kernel32.LoadResource.restype = wintypes.HGLOBAL
    kernel32.LoadResource.argtypes = [wintypes.HMODULE, wintypes.HRSRC]
    kernel32.LockResource.restype = ctypes.c_void_p
    kernel32.LockResource.argtypes = [wintypes.HGLOBAL]
    kernel32.FreeLibrary.argtypes = [wintypes.HMODULE]

    LOAD_LIBRARY_AS_DATAFILE = 0x02
    handle = kernel32.LoadLibraryExW(str(setup), None, LOAD_LIBRARY_AS_DATAFILE)
    if not handle:
        raise ctypes.WinError(ctypes.get_last_error(), f'LoadLibraryExW failed for {setup}')
    try:
        res = kernel32.FindResourceW(handle, make_int_resource(PAYLOAD_RESOURCE),
                                     make_int_resource(RT_RCDATA))
        if not res:
            raise ctypes.WinError(ctypes.get_last_error(), 'payload resource not found in setup.exe')
        size = kernel32.SizeofResource(handle, res)
        if not size:
            raise RuntimeError('embedded payload resource is empty')
        glob = kernel32.LoadResource(handle, res)
        if not glob:
            raise ctypes.WinError(ctypes.get_last_error(), 'LoadResource failed')
        lock = kernel32.LockResource(glob)
        if not lock:
            raise ctypes.WinError(ctypes.get_last_error(), 'LockResource failed')
        return ctypes.string_at(lock, size)
    finally:
        kernel32.FreeLibrary(handle)


def verify(setup, reference=None):
    embedded = read_embedded_payload(setup)
    magic = embedded[:4]
    if magic not in (b'TRL1', b'TRL2', b'TRLA'):
        raise RuntimeError(f'Embedded payload in {setup} has unrecognized magic {magic!r}')
    if reference is not None:
        expected = Path(reference).read_bytes()
        embedded_digest = hashlib.sha256(embedded).hexdigest()
        expected_digest = hashlib.sha256(expected).hexdigest()
        assert embedded_digest == expected_digest, (
            f'Setup embedded payload hash {embedded_digest} differs from reference {expected_digest}')
        print(f'PASS: setup.exe embedded {magic.decode()} payload matches reference: {len(embedded)} bytes')
        print(f'setup.exe: {setup.stat().st_size} bytes; reference payload: {Path(reference).stat().st_size} bytes')
    else:
        print(f'PASS: setup.exe embeds a valid {magic.decode()} payload: {len(embedded)} bytes')
        print(f'setup.exe: {setup.stat().st_size} bytes')


if __name__ == '__main__':
    args = [Path(a).resolve() for a in sys.argv[1:]]
    verify(*args)
