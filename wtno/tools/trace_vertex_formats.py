"""Compare AArch64 instruction counts of matched vertex conversions under QEMU."""
import os
from pathlib import Path
import re
import shlex
import subprocess
from tempfile import TemporaryDirectory

from test_vertex_formats import build
from trace_voice_mix import count


def main():
    with TemporaryDirectory() as folder:
        binary, log = Path(folder)/"vertex", Path(folder)/"trace"
        build(binary)
        runner = shlex.split(os.getenv("TEST_RUNNER", "qemu-aarch64 -cpu cortex-a57"))
        table = subprocess.check_output([os.getenv("NM","aarch64-linux-gnu-nm"), "-S", binary], text=True)
        for case, name in [(0,"color"), (1,"unpack2"), (3,"pack2"), (7,"unpack4"), (9,"pack4"),
                           (12,"pack_2101010")]:
            results, sums = [], []
            for idx, variant in enumerate(("ref","opt")):
                symbol = re.search(rf"^([0-9a-f]+) ([0-9a-f]+) T {variant}{case}$", table, re.M)
                if not symbol:
                    raise RuntimeError(f"Missing function {variant}{case}")
                span = f"0x{symbol[1]}+0x{symbol[2]}"
                checksum = subprocess.check_output([*runner, "-d", "in_asm,exec,nochain", "-dfilter",
                                                    span, "-D", log, binary, str(case*2+idx)], text=True)
                sums.append(checksum)
                results.append(count(log.read_text()))
            assert sums[0] == sums[1]
            print(f"{name} checksum={sums[0]} original={results[0]} optimized={results[1]}")


if __name__ == "__main__":
    main()
