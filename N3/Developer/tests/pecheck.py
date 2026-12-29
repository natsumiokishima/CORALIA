"""Static PE and CPU instruction spot checks only. No runtime validation."""
from pathlib import Path
import sys, subprocess, re

root = Path(sys.argv[1])
for kind in ('launcher','SSE42','AVX2','AVXVNNI','AVX512VNNI'):
    binary = root/'CORALIA.exe' if kind=='launcher' else root/'engine'/f'CORALIA_{kind}.exe'
    meta = subprocess.check_output(['objdump','-p',binary], text=True)
    assert 'file format pei-x86-64' in meta and '(PE32+)' in meta and 'Windows CUI' in meta, binary
    dlls = re.findall(r'DLL Name:\s*(\S+)', meta)
    assert dlls and all(re.fullmatch(r'(?:api-ms-win-crt-[\w-]+|shell32|kernel32)\.dll',d,re.I) for d in dlls),dlls
    avx = vnni = bmi = 0
    cmd = ['objdump','-d','--no-show-raw-insn',binary]
    proc = subprocess.Popen(cmd,stdout=subprocess.PIPE,text=True)
    for line in proc.stdout:
        asm = line.partition('\t')[2].split()
        if not asm: continue
        opcode = asm[1] if asm[0]=='{vex}' and len(asm)>1 else asm[0]
        avx += opcode.startswith('v')
        vnni += opcode.startswith('vpdp')
        bmi += opcode in ('pext','pdep')
    assert proc.wait()==0
    print(f'{binary.name} PE32+ x64, {len(dlls)} system DLLs, v*={avx}, vpdp*={vnni}, pext/pdep={bmi}',flush=True)
    assert bool(avx)==(kind in ('AVX2','AVXVNNI','AVX512VNNI')),binary
    assert bool(vnni)==(kind in ('AVXVNNI','AVX512VNNI')),binary
    if kind in ('launcher','SSE42'): assert not bmi,binary
