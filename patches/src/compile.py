"""Rebuild Lite's unprovisioned binary with Zig's clang and LLD."""
import json, os, subprocess, tempfile
from pathlib import Path
from elftools.elf.elffile import ELFFile
import ziglang

root = Path(__file__).resolve().parent
zig = Path(ziglang.__file__).parent / ('zig.exe' if os.name=='nt' else 'zig')
with tempfile.TemporaryDirectory() as tmp:
    obj = str(Path(tmp)/'mjhttp.o')
    elf = str(Path(tmp)/'mjhttp.elf')
    subprocess.run([zig,'cc','-target','thumb-freestanding-eabi','-mcpu=arm946e_s',
                    '-Os','-ffreestanding','-fno-builtin','-nostdlib','-fno-pic',
                    '-fno-jump-tables','-ffunction-sections','-Wall','-Werror',
                    '-c','mjhttp.c','-o',obj],cwd=root,check=True)
    subprocess.run([zig,'ld.lld','-T','link.ld',obj,'-o',elf],cwd=root,check=True)
    with open(elf,'rb') as f:
        image=ELFFile(f)
        section=image.get_section_by_name('.text')
        assert [s.name for s in image.iter_sections() if s['sh_flags'] & 2]==['.text']
        assert section['sh_addr']==0x17a700
        code=section.data()
        symbols={s.name:hex(s['st_value'] & (~1 if s['st_info']['type']=='STT_FUNC' else -1))
                 for s in image.get_section_by_name('.symtab').iter_symbols()
                 if s['st_info']['type'] in ('STT_FUNC','STT_OBJECT')}
        assert symbols['lite_init']=='0x17a700'
        at=int(symbols['auth_slot'],16)-0x17a700
        assert code[at:at+49]==bytes(49)
        # v7.44 is smaller than v7.43 because sends() is no longer expanded at every call.
        # Fill up to the old size, so an update also overwrites the old code behind it.
        used=len(code)
        code=code.ljust(85969,b'\xff')
        (root.parent/'mjhttp.bin').write_bytes(code)
        (root.parent/'mjhttp.syms.json').write_text(json.dumps(symbols,sort_keys=True,indent=1)+'\n')
        print('Thumb code and data:',used,'bytes, padded to',len(code))
