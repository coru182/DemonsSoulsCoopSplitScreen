#!/bin/bash
# PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk ./build.sh -> des-split-test.elf
set -euo pipefail; cd "$(dirname "$0")"; S="${PS5_PAYLOAD_SDK:?}"; V="${LLVM_SUFFIX:--18}"; export PATH="$PATH:$S/bin"
clang$V -target x86_64-unknown-none -ffreestanding -fPIE -fvisibility=hidden -mno-red-zone -fno-stack-protector -fno-builtin -fno-jump-tables -fno-vectorize -fno-slp-vectorize -O2 -Wall -Werror -c blob.c -o blob.o
ld.lld$V -m elf_x86_64 --no-relax -e hook_step -T syms.ld -o blob.elf blob.o
llvm-objcopy$V -O binary -j .text blob.elf blob.bin
python3 -I - "$(llvm-nm$V blob.elf)" "$(llvm-size$V -A blob.elf)" <<'P'
import sys
b=open('blob.bin','rb').read(); sy={l.split()[2]:int(l.split()[0],16) for l in sys.argv[1].splitlines()}
for l in sys.argv[2].splitlines():
    f=l.split()
    if len(f)==3 and f[0].startswith('.') and f[0] not in('.text',) and f[1]!='0': sys.exit('data next to execute-only code: '+l)
assert len(b)<=0x1e7c000-0x1e78500
open('blob_bin.h','w').write('#define BLOB_STEP 0x%xu\n#define BLOB_GETPAD 0x%xu\n#define BLOB_VIEW 0x%xu\n#define BLOB_BLIT 0x%xu\n#define BLOB_LOD 0x%xu\n#define BLOB_SKIN 0x%xu\n#define BLOB_NEAR1 0x%xu\n#define BLOB_NEAR2 0x%xu\n#define BLOB_SR 0x%xu\n#define BLOB_USESR 0x%xu\n#define BLOB_BIAS 0x%xu\n#define BLOB_CAMERA 0x%xu\n#define BLOB_RJOB 0x%xu\n#define BLOB_RELIEF 0x%xu\n#define BLOB_SCENE 0x%xu\n#define BLOB_RESULTS 0x%xu\n#define BLOB_OURS 0x%xu\n#define BLOB_HIT 0x%xu\n#define BLOB_HIT1 0x%xu\n#define BLOB_DECIDE 0x%xu\nstatic const unsigned char BLOB[%d] = {%s};\n'%(sy['hook_step'],sy['hook_getpad'],sy['hook_view'],sy['hook_blit'],sy['hook_lod'],sy['hook_skin'],sy['hook_near1'],sy['hook_near2'],sy['hook_upscale'],sy['hook_use_upscaler'],sy['hook_bias'],sy['hook_camera'],sy['hook_relief_job'],sy['hook_relief'],sy['hook_scene'],sy['hook_results'],sy['hook_ours'],sy['hook_hit'],sy['hook_hit1'],sy['hook_decide'],len(b),','.join(map(str,b))))
print('routine: %d bytes'%len(b))
P
# the SDK's start-up code stops before main, with no message, on a firmware it does not know (release of 2026-11-19: no 14.23)
llvm-objdump$V -d --no-show-raw-insn "$S/target/lib/crt1.o" | grep '0x14230000' >/dev/null || { echo 'this SDK does not support firmware 14.23'; exit 1; }
# The SDK's start-up looks for the IOMMU driver by following every pointer-like value in the kernel's data, at each launch. Nothing
# here uses it, and one wrong pointer can take the console down: build the start-up file without that search (kernel.c of the same SDK)
C="${PS5_SDK_SOURCE:?path of the ps5-payload-dev/sdk source}"; T="$(mktemp -d)"; cp -r "$C/." "$T/sdk"; rm -f "$T"/sdk/crt/*.o
python3 -I - "$T/sdk/crt/kernel.c" <<'P'
import sys
p=sys.argv[1]; s=open(p).read(); a="""  if(!(KERNEL_ADDRESS_IOMMU_SOFTC=kernel_find_iommu_softc())) {
    return -ENOSYS;
  }
"""
assert s.count(a)==1; s=s.replace(a,""); i=s.index("static unsigned long\nkernel_find_iommu_softc(void)"); j=s.index("\n}\n",i)+3
s=s[:i]+s[j:]
i=s.index("static int\nkernel_is_heap_addr("); j=s.index("\n}\n",i)+3; assert s.count("kernel_is_heap_addr")==1
open(p,"w").write(s[:i]+s[j:])
P
make -C "$T/sdk/crt" CC="clang$V" LD="ld.lld$V" AR="llvm-ar$V" crt1.o >/dev/null
llvm-nm$V "$T/sdk/crt/crt1.o" | grep -q find_iommu && { echo 'search still there'; exit 1; }
[ -z "${KEEP_CRT:-}" ] || cp "$T/sdk/crt/crt1.o" "$KEEP_CRT"
mkdir -p "$T/lib"; cp "$T/sdk/crt/crt1.o" "$T/lib/"
X=(); [ "$(clang$V -dumpversion | cut -d. -f1)" -lt 20 ] && X+=("$T/lib/crt1.o")
clang$V --sysroot="$S" -target x86_64-sie-ps5 -isysroot "$S" -isystem "$S/target/include" -L "$S/target/lib" -L "$S/target/user/homebrew/lib" -fno-stack-protector -fno-plt -femulated-tls -Wall -O2 \
  -Wl,--build-id=sha1 -o des-split-test.elf main.c -lc -lkernel_web -lSceLibcInternal "${X[@]}"
ls -l des-split-test.elf; sha256sum des-split-test.elf
