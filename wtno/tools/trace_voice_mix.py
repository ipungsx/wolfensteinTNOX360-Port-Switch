"""Count guest instructions inside sub_82F60D98 only, using QEMU user-mode logs.

Run from the repo root with CXX, TEST_CXXFLAGS, TEST_RUNNER and NM set for
your ARM64 target. Optional argument: path to the version of wtno_cpu.cpp
to measure. Run twice to compare the same harness against two revisions.
"""
from pathlib import Path
import os
import re
import shlex
import subprocess
import sys
from tempfile import TemporaryDirectory


def count(log):
    blocks = {}
    for chunk in log.split("----------------"):
        ins = re.findall(r"^0x([0-9a-f]+): +[0-9a-f]+ +(\w+)", chunk, re.M)
        if ins:
            blocks[int(ins[0][0], 16)] = len(ins)
    traces = re.findall(r"Trace \d+: \w+ \[\w+/(\w+)/", log)
    if not traces:
        raise RuntimeError("No QEMU execution trace for the mixer")
    return sum(blocks[int(pc, 16)] for pc in traces)


def run():
    path = Path(sys.argv[1] if len(sys.argv) > 1 else "wtno/src/wtno_cpu.cpp")
    from test_voice_mix import mixer_source
    source = mixer_source(path.read_text()) + r"""
int main(int argc,char** argv){
  Ctx ctx;
  alignas(16) uint8_t b[8192] = {};
  auto set=[&](unsigned p,uint32_t v){StoreBeF32(b,p,std::bit_cast<float>(v));};
  unsigned inputs=argv[1][0]-'0';
  set(0,1024); set(4,4096); set(8,128); set(12,argv[2][0]=='1'?512:0);
  set(20,inputs*128); set(24,inputs); set(28,argv[3][0]-'0'); set(32,1); set(36,0);
  for(unsigned i=128;i<8192;i+=4)StoreBeF32(b,i,float(i)*.0001f);
  sub_82F60D98(ctx,b);
  unsigned sum=0;
  for(unsigned i=4096;i<7168;++i) sum=sum*33+b[i];
  printf("%08x",sum);
}
"""
    with TemporaryDirectory() as folder:
        binary, log = Path(folder) / "mix", Path(folder) / "trace"
        compiler = os.getenv("CXX", "aarch64-linux-gnu-g++")
        flags = shlex.split(os.getenv("TEST_CXXFLAGS", "-mcpu=cortex-a57 -static"))
        runner = shlex.split(os.getenv("TEST_RUNNER", "qemu-aarch64 -cpu cortex-a57"))
        subprocess.run([compiler, "-O3", "-std=c++23", *flags, "-x", "c++", "-", "-o", binary],
                       input=source, text=True, check=True)
        table = subprocess.check_output([os.getenv("NM", "aarch64-linux-gnu-nm"), "-S", binary], text=True)
        symbol = re.search(r"^([0-9a-f]+) ([0-9a-f]+) T sub_82F60D98$", table, re.M)
        if not symbol:
            raise RuntimeError("Expected a standalone mixer symbol")
        span = f"0x{symbol[1]}+0x{symbol[2]}"
        for n, out in (("1","1"), ("1","2"), ("2","1"), ("2","2"), ("1","6"), ("2","6"), ("6","2"), ("6","6")):
            for ramp in ("0", "1"):
                checksum = subprocess.check_output([*runner, "-d", "in_asm,exec,nochain", "-dfilter",
                                                   span, "-D", log, binary, n, ramp, out], text=True)
                print(f"inputs={n} outputs={out} ramp={ramp} checksum={checksum} instructions={count(log.read_text())}")


if __name__ == "__main__":
    run()
