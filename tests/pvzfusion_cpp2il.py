"""Compare isolated recovered CIL bodies with the 4.2 x64 machine code."""

import argparse
import hashlib
import json
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'plugins/pvzfusion/tools'))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'build/pvzfusion/vendor'))

import unicorn as uc
from all import DLL, METADATA, WORK
from data_link import BASE, Image
from unicorn import x86_const as amd

METHODS = {
    'Lawnf::GetBoxXFromColumn': 0x8C2870,
    'GridSystem::get_ColumnWidth': 0x479700,
    'GridSystem::get_GridMinX': 0x479830,
    'PeaShooterZ::GetBulletDamage': 0x702B00,
    'CherryShooterZ::GetBulletDamage': 0x6B3BA0,
    'Zombie::ChangeStatus': 0x73A060,
    'InGameTool::ResolveCooldown': 0x8322D0,
    'RhythmGame.NoteJudgeSystem::JudgeHoldReleasedEarly': 0x99DFB0,
}
OBJ, STACK, EXIT = 0x300000, 0x400000, 0x600000


def check_calls(rows):
    # MethodDef row IDs overlap across these DLLs. Follow actual assembly
    # references, including a method instantiated with a generic argument.
    verified_keys = {(r['Assembly'], r['Signature']) for r in rows if r['Status'] == 'il-verified'}
    for caller, target in (
        ('ResourcesManager::LoadNormalSkin', '!!0[] Core.Lawnf::GetEnumValues<T>()'),
        ('Zombie::Start', 'UnityEngine.Material Core.GameMaterial::GetMaterial(Core.MaterialType)'),
    ):
        site = next(r for r in rows if r['Assembly'] == 'Assembly-CSharp' and r['Method'] == caller)
        if ('Core', target) not in verified_keys or {'Assembly': 'Core', 'Signature': target} not in site[
            'GameCalls'
        ]:
            raise ValueError(f'Unresolved call from {caller} to {target}')
    if (
        'NewPVZ',
        'System.String NewPVZ.GameLevel.PlayerSaveDirectory::GetDirectory(System.String)',
    ) not in verified_keys:
        raise ValueError('Save directory method missing from NewPVZ')
    # Key by RVA to distinguish both UIResourcesLoader.Push overloads.
    targets = {
        0xD01C70: (
            'System.Enum::GetName(',
            'UnityEngine.Resources::Load<!!1>(',
            '::op_Equality(',
            '::Add(!0, !1)',
        ),
        0x479500: ('BoardGrid[0..., 0...]::Get(', 'GridSystem::InitBoxInfo()'),
        0x786900: ('IEnumerator::MoveNext()', 'IEnumerator::get_Current()', 'IDisposable::Dispose()'),
        0x786FC0: ('List`1<UnityEngine.GameObject>::Add(', 'ResourcesManager::LoadGridItem('),
        0x792DB0: ('ResourcesManager::LoadNormalSkin()', '::get_Key()', 'GetValueOrDefault<PlantType,'),
        0x7CD9C0: ('Enumerator<UnityEngine.Collider2D>::get_Current()', 'Behaviour::set_enabled('),
        0x7AF970: ('MusicUpdater::.ctor(UnityEngine.AudioSource, UnityEngine.AudioSource)',),
        0x7A7270: ('UnityEngine.Vector3::.ctor(', 'Transform::set_position('),
        0x979EC0: ('UnityEngine.Vector2::get_zero()',),
        0x960240: ('BaseMenu::OnHide()', 'BaseMenu::set_Interactable(', 'List`1<BaseMenu>::Add('),
        0x9606E0: ('BaseMenu::set_Interactable(', 'Enumerator<BaseMenu>::get_Current()'),
        0x95FF80: ('BaseMenu::OnExit()', 'BaseMenu::OnBackEnter()', 'BaseMenu::set_Interactable('),
        0x793B40: ('List`1<ZombieType>::Add(', 'List`1<ParticleType>::Add(', '::get_Key()'),
        0x774D10: ('PlantDataAsset::CreateRuntimeData()', '::get_Key()', '::get_Value()'),
        0x77AC50: ('ZombieDataAsset::CreateRuntimeData()', '::get_Key()', '::get_Value()'),
        0x747700: ('List`1<Zombie>::Add(', 'UnityEngine.Renderer::set_material('),
    }
    verified = {r['Rva']: r for r in rows if r['Status'] == 'il-verified'}
    for rva, calls in targets.items():
        if rva not in verified:
            raise ValueError(f'Unverified call site in method at RVA {rva:#x}')
        row = verified[rva]
        for call in calls:
            if not any(call in target for target in row['Calls']):
                raise ValueError(f"Missing call {call} in {row['Method']}")
    # Folded native constructors share an RVA across different managed types.
    verified_names = {r['Method']: r['Calls'] for r in rows if r['Status'] == 'il-verified'}
    for child, parent in (
        ('BaseBulletMovement', 'BulletMovement'),
        ('Bullet_basketball', 'Bullet_cabbage'),
        ('GameLevel.ScratchOffLevelData', 'GameLevel.ChallengeLevelData'),
    ):
        if verified_names.get(f'{child}::.ctor') != [f'System.Void {parent}::.ctor()']:
            raise ValueError(f'Folded constructor for {child} does not initialize {parent}')


def verify_skin_calls(base, folder, img):
    """Compare the fixed call sequence without entering any Unity callee."""
    data = (WORK / 'fixture/data' / METADATA).read_bytes()
    table, table_size, pool, pool_size = struct.unpack_from('<4I', data, 8)

    def literal(handle):
        # IL2CPP v31 stores a tagged string-literal index in a fresh PE image.
        index = (handle & 0x1FFFFFFE) >> 1
        if handle >> 29 != 5 or not handle & 1 or index * 8 >= table_size:
            raise ValueError(f'Invalid metadata string handle {handle:#x}')
        size, start = struct.unpack_from('<II', data, table + index * 8)
        if start + size > pool_size:
            raise ValueError('String runs past the metadata literal pool')
        return data[pool + start : pool + start + size].decode('utf8')

    cpu = uc.Uc(uc.UC_ARCH_X86, uc.UC_MODE_64)
    for section in (b'il2cpp', b'.data', b'.rdata'):
        rva, vs, off, size = img.sections[section]
        cpu.mem_map(BASE + rva, (vs + 4095) & ~4095)
        cpu.mem_write(BASE + rva, img.buf[off : off + min(size, vs)])
    cpu.mem_map(STACK, 4096)
    rsp = STACK + 0x800
    cpu.reg_write(amd.UC_X86_REG_RSP, rsp)
    cpu.reg_write(amd.UC_X86_REG_R15, OBJ)
    # Start at the post-init entry, with both nested metadata guards set.
    # String references are decoded from the unmodified handles by literal().
    cpu.mem_write(BASE + 0x38BB717, b'\x01\x01')
    native = []

    def capture(machine, address, size, user_data):
        if machine.reg_read(amd.UC_X86_REG_RCX) != OBJ or machine.reg_read(amd.UC_X86_REG_RSP) != rsp - 8:
            raise ValueError('Unexpected receiver or stack at LoadPlant')
        target = struct.unpack('<Q', machine.mem_read(rsp - 8, 8))[0]
        native.append(
            [
                machine.reg_read(amd.UC_X86_REG_EDX),
                literal(machine.reg_read(amd.UC_X86_REG_R8)),
                literal(machine.reg_read(amd.UC_X86_REG_R9)),
                literal(struct.unpack('<Q', machine.mem_read(rsp + 32, 8))[0]),
            ]
        )
        machine.reg_write(amd.UC_X86_REG_RSP, rsp)
        machine.reg_write(amd.UC_X86_REG_RIP, target)

    callee = BASE + 0x792A30
    cpu.hook_add(uc.UC_HOOK_CODE, capture, begin=callee, end=callee)
    end = BASE + 0x7927E9
    cpu.emu_start(BASE + 0x7898B6, end, count=15000)
    if cpu.reg_read(amd.UC_X86_REG_RIP) != end or len(native) != 761:
        raise ValueError(f'Incomplete native resource trace ({len(native)} calls)')
    out = subprocess.check_output(
        ['dotnet', base / 'artifacts/bin/FusionIL/release/FusionIL.dll', 'skin-calls', folder], text=True
    )
    managed = [json.loads(s) for s in out.splitlines()]
    for i, (a, b) in enumerate(zip(native, managed, strict=True)):
        if a != b:
            raise ValueError(f'LoadPlant argument mismatch at call {i + 1}: {a!r} vs {b!r}')
    return len(native)


def verify(mode):
    base = WORK / 'cpp2il'
    folder = base / mode
    rows = [json.loads(s) for s in (folder / 'methods.jsonl').read_text(encoding='utf8').splitlines()]
    if mode == 'smoke' and (len(rows) != 59 or any(r['Status'] != 'il-verified' for r in rows)):
        raise ValueError('Expected all 59 focus methods to pass IL verification')
    if mode == 'all':
        definitions = {(r['Assembly'], r['Signature']) for r in rows}
        for row in rows:
            if row['Status'] == 'il-verified':
                for call in row['GameCalls']:
                    if (call['Assembly'], call['Signature']) not in definitions:
                        raise ValueError(f"Unknown game call in {row['Method']}: {call}")
    check_calls(rows)
    checked = {r['Method']: r['Rva'] for r in rows if r['Status'] == 'il-verified'}
    for name, rva in METHODS.items():
        if checked.get(name) != rva:
            raise ValueError(f'Missing verified method {name}')
    for name in [
        'GameAPP::Awake',
        'ResourcesManager::LoadSkin',
        'BaseBulletMovement::.ctor',
        'GameAPP::Start',
        'GameAPP::LoadResources',
        'GameAPP::Update',
        'Board::Awake',
        'Board::Start',
        'Board::Update',
        'Plant::Awake',
        'Plant::Start',
        'Zombie::Awake',
        'Zombie::Start',
        'UIMgr::EnterMainMenu',
        'UIResourcesLoader::PopAll',
        'PlantDataManager::Init',
        'ZombieDataManager::LoadData',
        'PlantDataAsset::CreateRuntimeData',
        'ZombieDataAsset::CreateRuntimeData',
        'PlantDataAsset::get_PlantType',
        'ZombieDataAsset::get_ZombieType',
    ]:
        if name not in checked:
            raise ValueError(f'Lifecycle verification regressed at {name}')
    out = subprocess.check_output(
        ['dotnet', base / 'artifacts/bin/FusionIL/release/FusionIL.dll', 'probe', folder], text=True
    )
    vectors = [json.loads(s) for s in out.splitlines()]
    img = Image(WORK / 'fixture/data' / DLL)
    compare_original(img, vectors, 'CIL')
    verify_recovery(base, folder, img, vectors, checked)


def compare_original(img, vectors, backend):
    """Replay a captured result matrix using the unmodified x64 image."""
    if [v[0] for v in vectors] != list(range(-64, 64)) or any(len(v) != len(METHODS) + 4 for v in vectors):
        raise ValueError('Unexpected probe input coverage')
    cpu = uc.Uc(uc.UC_ARCH_X86, uc.UC_MODE_64)
    for section in (b'il2cpp', b'.rdata'):
        rva, vs, off, size = img.sections[section]
        cpu.mem_map(BASE + rva, (vs + 4095) & ~4095)
        cpu.mem_write(BASE + rva, img.buf[off : off + min(size, vs)])
    for page in (OBJ, STACK, EXIT):
        cpu.mem_map(page, 4096)
    rsp = STACK + 0x808
    cpu.mem_write(rsp, struct.pack('<Q', EXIT))
    for v in vectors:
        n = v[0]
        for index, (method, rva) in enumerate(METHODS.items(), 1):
            cpu.mem_write(OBJ + 208, struct.pack('<i', n * 17))
            cpu.mem_write(OBJ + 120, struct.pack('<i', n & 3))
            cpu.mem_write(OBJ + 0x24, struct.pack('<i', v[-3]))
            cpu.reg_write(amd.UC_X86_REG_XMM1, v[-2] & 0xFFFFFFFF)
            cpu.reg_write(amd.UC_X86_REG_XMM2, v[-1] & 0xFFFFFFFF)
            cpu.reg_write(amd.UC_X86_REG_RSP, rsp)
            cpu.reg_write(amd.UC_X86_REG_RCX, n & 0xFFFFFFFF if index == 1 else OBJ)
            cpu.reg_write(amd.UC_X86_REG_RDX, n & 0xFFFFFFFF if index == 6 else 0)
            cpu.reg_write(amd.UC_X86_REG_R8, 0)
            cpu.emu_start(BASE + rva, EXIT, count=256)
            if cpu.reg_read(amd.UC_X86_REG_RIP) != EXIT or cpu.reg_read(amd.UC_X86_REG_RSP) != rsp + 8:
                raise ValueError(f'Incomplete return in {method}')
            if index == 6:
                original = struct.unpack('<I', cpu.mem_read(OBJ + 120, 4))[0]
            elif index == 8:
                original = cpu.reg_read(amd.UC_X86_REG_AL)
            else:
                reg = amd.UC_X86_REG_XMM0 if index <= 3 or index == 7 else amd.UC_X86_REG_RAX
                original = cpu.reg_read(reg) & 0xFFFFFFFF
            if original != v[index] & 0xFFFFFFFF:
                raise ValueError(f'{method} n={n} x64={original:x} {backend}={v[index]:x}')


def verify_recovery(base, folder, img, vectors, checked):
    if checked.get('ResourcesManager::LoadNormalSkin') != 0x7874A0:
        raise ValueError('LoadNormalSkin did not pass IL verification')
    enums = json.loads(
        subprocess.check_output(
            ['dotnet', base / 'artifacts/bin/FusionIL/release/FusionIL.dll', 'enum-values', folder], text=True
        )
    )
    if enums != {'NewTravel.PlantType': 1, 'PlantType': 784, 'ZombieType': 244}:
        raise ValueError(f'Unexpected enum coverage {enums}')
    result = {
        'enum_lengths': enums,
        'fixed_load_plant_calls': verify_skin_calls(base, folder, img),
        'methods': list(METHODS),
        'cases': len(vectors) * len(METHODS),
        'backend': '.NET isolated CIL vs Unicorn x64',
        'assembly_sha256': hashlib.sha256((folder / 'managed/Assembly-CSharp.dll').read_bytes()).hexdigest(),
        'core_sha256': hashlib.sha256((folder / 'managed/Core.dll').read_bytes()).hexdigest(),
    }
    (folder / 'differential.json').write_text(json.dumps(result, indent=2), encoding='utf8')
    print('PASS', result)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--mode', choices=['smoke', 'all'], default='all')
    verify(parser.parse_args().mode)
