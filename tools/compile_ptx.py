"""Build a CUDA PTX file on Windows with NVIDIA NVRTC and the Python standard library."""

import argparse
import ctypes as c
import os
from pathlib import Path
import sys


def bind(dll, name, *arguments, result=c.c_int):
    function = getattr(dll, name)
    function.argtypes = arguments
    function.restype = result
    return function


def compile_source(dll, source, arch):
    program = c.c_void_p()
    create = bind(dll, "nvrtcCreateProgram", c.POINTER(c.c_void_p), c.c_char_p, c.c_char_p,
                  c.c_int, c.POINTER(c.c_char_p), c.POINTER(c.c_char_p))
    compile_program = bind(dll, "nvrtcCompileProgram", c.c_void_p, c.c_int, c.POINTER(c.c_char_p))
    destroy = bind(dll, "nvrtcDestroyProgram", c.POINTER(c.c_void_p))
    error_string = bind(dll, "nvrtcGetErrorString", c.c_int, result=c.c_char_p)

    def check(result):
        if result:
            raise RuntimeError(error_string(result).decode("utf-8", errors="replace"))

    def read_buffer(size_fn, data_fn):
        size = c.c_size_t()
        check(bind(dll, size_fn, c.c_void_p, c.POINTER(c.c_size_t))(program, c.byref(size)))
        data = c.create_string_buffer(size.value)
        check(bind(dll, data_fn, c.c_void_p, c.POINTER(c.c_char))(program, data))
        return data.raw.removesuffix(b"\0")

    check(create(c.byref(program), source.read_bytes(), source.name.encode("utf-8"), 0, None, None))
    try:
        arch_opt = f"--gpu-architecture={arch}".encode("utf-8")
        options = (c.c_char_p * 2)(arch_opt, b"--std=c++17")
        status = compile_program(program, len(options), options)
        log = read_buffer("nvrtcGetProgramLogSize", "nvrtcGetProgramLog")
        if log:
            print(log.decode("utf-8", errors="replace"), file=sys.stderr)
        check(status)
        return read_buffer("nvrtcGetPTXSize", "nvrtcGetPTX")
    finally:
        destroy(c.byref(program))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("nvrtc_dll", type=Path)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--arch", default="compute_120")
    args = parser.parse_args()
    dll = args.nvrtc_dll.resolve(strict=True)
    # NVRTC loads its builtins with the Windows DLL search path during compilation.
    os.environ["PATH"] = os.pathsep.join((str(dll.parent), os.environ.get("PATH", "")))
    with os.add_dll_directory(str(dll.parent)):
        ptx = compile_source(c.CDLL(str(dll)), args.source, args.arch)
    args.output.write_bytes(ptx)
    print(f"{args.source.name}: {len(ptx)} bytes of {args.arch} PTX")


if __name__ == "__main__":
    main()
