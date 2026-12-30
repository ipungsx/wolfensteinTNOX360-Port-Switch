"""Count in-function AArch64 instructions in the SDK draw helpers under QEMU."""
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
from tempfile import TemporaryDirectory

from test_draw_paths import draw_helpers, sdk
from trace_voice_mix import count

root = Path(sys.argv[1]) if len(sys.argv)>1 else sdk
source = draw_helpers(root) + r"""
extern "C" __attribute__((noinline,noipa)) void convert(
    const uint8_t* data, unsigned n, bool wide, xenos::Endian order, bool restart,
    uint32_t reset, uint32_t offset, uint32_t* out, uint32_t& mn, uint32_t& mx) {
  IndicesDe32<true>(data,n,wide,order,restart,reset,offset,out,mn,mx);
}
int main(int argc,char** argv) {
  constexpr unsigned n=4096;
  uint32_t input[n],out[n],lo,hi;
  for(unsigned i=0;i<n;++i) input[i]=i%13==0 ? 0 : i*1234567;
  convert((const uint8_t*)input,n,argv[1][0]=='1',xenos::Endian(argv[2][0]-'0'),
          argv[3][0]=='1',0,0xfffffe,out,lo,hi);
  uint32_t hash=lo*33+hi;
  for(auto w:out) hash=hash*33+w;
  printf("%08x",hash);
}
"""
source = source.replace("void IndicesDe32(", "__attribute__((always_inline)) inline void IndicesDe32(")
with TemporaryDirectory() as folder:
    binary,log=Path(folder)/"draw",Path(folder)/"trace"
    compiler=os.getenv("CXX","aarch64-linux-gnu-g++")
    flags=shlex.split(os.getenv("TEST_CXXFLAGS","-mcpu=cortex-a57 -static"))
    runner=shlex.split(os.getenv("TEST_RUNNER","qemu-aarch64 -cpu cortex-a57"))
    subprocess.run([compiler,"-O3","-std=c++23",*flags,"-x","c++","-","-o",binary],
                   input=source,text=True,check=True)
    table=subprocess.check_output([os.getenv("NM","aarch64-linux-gnu-nm"),"-S",binary],text=True)
    symbol=re.search(r"^([0-9a-f]+) ([0-9a-f]+) T convert$",table,re.M)
    if not symbol:
        raise RuntimeError("Expected a standalone conversion function")
    span=f"0x{symbol[1]}+0x{symbol[2]}"
    for wide,order in [("0","1"),("1","2")]:
        for restart in ("0","1"):
            checksum=subprocess.check_output([*runner,"-d","in_asm,exec,nochain","-dfilter",span,
                                               "-D",log,binary,wide,order,restart],text=True)
            print(f"width={16 if wide=='0' else 32} restart={restart} checksum={checksum} instructions={count(log.read_text())}")
