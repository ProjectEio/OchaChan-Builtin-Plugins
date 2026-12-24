"""Isolated Windows x64 FEXCore build for pvzfusion. Never modifies the PE32 build."""

if __package__:
    from . import pvz_fex
else:
    import pvz_fex

PROJECT = pvz_fex.ROOT / 'plugins/pvzfusion/fex'
OUT = pvz_fex.ROOT / 'build/pvzfusion/fex'


def patch(src):
    # This copy uses a private 64-bit yield instruction without the 32-bit gates.
    path = src / 'FEXCore/Source/Interface/Core/OpcodeDispatcher.cpp'
    data = path.read_text(encoding='utf8')
    start = data.index('    if (!Is64BitMode && Literal == 0xf1) {')
    end = data.index(
        '      CalculateDeferredFlags();', data.index('if (!Is64BitMode && Literal == 0xf2)', start)
    )
    data = data[:start] + '    if (Is64BitMode && Literal == 0xf2) {\n' + data[end:]
    path.write_text(data, encoding='utf8', newline='\n')


def configure(offline):
    return pvz_fex.configure_fex(PROJECT, OUT, 'FEX-2611.1-pvzfusion64', offline, patch)


def build(offline, jobs, output=None):
    pvz_fex.build_module('pvzfusion', 'pvzfusion', configure(offline), jobs, output)


if __name__ == '__main__':
    pvz_fex.main(build)
