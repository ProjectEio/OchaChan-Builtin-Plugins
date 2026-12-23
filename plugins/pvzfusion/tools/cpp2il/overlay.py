"""Generate a small source overlay for one pinned Cpp2IL.Core checkout."""

from pathlib import Path

REVISION = 'aa09dc95ed7f4857b4e59b25835480bb63081cf6'


def prepare(upstream: Path, output: Path):
    # Keep upstream clean. MSBuild substitutes only these translation units.
    output.mkdir(exist_ok=True, parents=True)

    def patch(name, changes):
        src = (upstream / 'Cpp2IL.Core' / name).read_text(encoding='utf-8-sig')
        for anchor, value in changes:
            if src.count(anchor) != 1:
                raise ValueError(f'Unexpected Cpp2IL source {name} at {anchor[:50]}')
            src = src.replace(anchor, value)
        target = output / Path(name).name
        if not target.exists() or target.read_text(encoding='utf8') != src:
            target.write_text(src, encoding='utf8', newline='\n')

    patch(
        'ISIL/FieldReference.cs',
        [
            (
                '    public int Offset = offset;',
                '''    public int Offset = offset;
    public FieldAnalysisContext? Container;''',
            ),
        ],
    )
    # Give the conversions their own SSA definitions. Treating them as moves
    # makes copy propagation erase the conversion before the CIL emitter runs.
    ops = {'ToI4': 'Int32', 'ToI8': 'Int64', 'ToR4': 'Single', 'ToR8': 'Double'}
    predicates = ('FloatUnordered', 'FloatEqualOrUnordered', 'FloatLessOrUnordered')
    binary = {'Product32': 'Int64', 'Shr32': 'Int32', 'Shr64': 'Int64'}
    unary = {**ops, 'ProductHigh32': 'Int32'}
    patch(
        'ISIL/OpCode.cs',
        [
            (
                '    Throw\n}',
                '    Throw,\n    '
                + ', '.join(
                    [
                        *unary,
                        *binary,
                        *predicates,
                        'GetRectangular',
                        'UnboxValue',
                        'DisposeEnumerator',
                        'CheckReference',
                        'CastReference',
                    ]
                )
                + '\n}',
            )
        ],
    )
    patch(
        'Analysis/StackAnalyzer.cs',
        [
            (
                '        analyzer.TraverseGraph(graph.EntryBlock);',
                '''        // MSVC sometimes restores the frame via LEA R11,[rsp+N];
        // MOV <saved>,[r11+offset]; ...; MOV rsp,r11. Count it like ADD rsp,N.
        foreach (var block in graph.Blocks)
        {
            int? restore = null;
            foreach (var ins in block.Instructions)
            {
                if (ins is { OpCode: OpCode.Move, Operands: [Register { Name: "r11" },
                    AddressOf { Target: StackOffset { Offset: > 0 } displacement }] })
                    restore = displacement.Offset;
                else if (restore.HasValue && ins is { OpCode: OpCode.Move, Operands:
                    [Register { Name: "rsp" }, Register { Name: "r11" }] })
                {
                    ins.OpCode = OpCode.ShiftStack;
                    ins.SetOperands(new Immediate(restore.Value));
                    restore = null;
                }
                else if (ins is not { OpCode: OpCode.Move, Operands:
                    [Register { Name: not ("rsp" or "r11") }, MemoryOperand { Base: Register { Name: "r11" } }] })
                    restore = null;
            }
        }
        analyzer.TraverseGraph(graph.EntryBlock);''',
            ),
            (
                '        if (analyzer._outGoingState.TryGetValue(graph.ExitBlock, out var outDelta) && outDelta.Size != 0)',
                '''        // The x64 lifter appends an artificial return after the final
        // exception helper. Its frame is unwound, not returned to the caller.
        // Check every normal exit separately, independent of graph walk order.
        foreach (var exit in graph.ExitBlock.Predecessors)
        if (analyzer._outGoingState.TryGetValue(exit, out var outDelta) && outDelta.Size != 0
            && !(exit.Instructions is [{ OpCode: OpCode.Return }] && exit.Predecessors.Count != 0
                && exit.Predecessors.All(pred => pred.Instructions.LastOrDefault() is
                    { IsCall: true, Operands: [Immediate address, ..] } &&
                    !method.AppContext.MethodsByAddress.ContainsKey(address.UnsignedValue) &&
                    // The invalid-cast helper at 36EE20 calls 36FC80 and ends in INT3.
                    (address.UnsignedValue is 0x18036FC80 or 0x18036FD50 or 0x18036EE20 ||
                     ThrowHelperRecovery.GetThrownException(method.AppContext, address.UnsignedValue) != null))))''',
            ),
        ],
    )
    patch(
        'Analysis/MetadataResolver.cs',
        [
            (
                '                    if (callInstruction.Destination is LocalVariable produced && method.ControlFlowGraph!.Instructions.Any(i => i.Sources.Any(s => ReferenceEquals(s, produced))))',
                '''                    // These pinned runtime routines unconditionally raise,
                    // even if the lifter invents a use in its synthetic return.
                    if (target is not (0x18036FCC0 or 0x18036FCB0) &&
                        callInstruction.Destination is LocalVariable produced && method.ControlFlowGraph!.Instructions.Any(i => i.Sources.Any(s => ReferenceEquals(s, produced))))''',
            ),
            (
                '            if (keyFunctionAddresses.IsKeyFunctionAddress(target))',
                '''            // Fusion 4.2 uses a second thunk for metadata handles, including
            // exception-only paths. Resolve it before method-info inference reuses
            // the previous managed call's registers as a generic target.
            if (target == 0x18036FA80 && callInstruction is
                { OpCode: OpCode.Call, Operands: [_, var result, var metadata, ..] })
            {
                callInstruction.OpCode = OpCode.Move;
                callInstruction.SetOperands(result, metadata);
                continue;
            }
            if (keyFunctionAddresses.IsKeyFunctionAddress(target))''',
            ),
            (
                '            if (instruction.OpCode != OpCode.IndirectCall)',
                '''            bool tail = instruction.OpCode == OpCode.IndirectJump;
            if (instruction.OpCode != OpCode.IndirectCall && !tail)''',
            ),
            (
                '            instruction.OpCode = OpCode.Call; // same operand layout as IndirectCall, and we\'ve resolved it now',
                '''            if (tail && (!method.IsVoid || !resolved.IsVoid)) continue;
            instruction.FusionVirtual = true;
            instruction.FusionTail = tail;
            instruction.OpCode = OpCode.Call;''',
            ),
        ],
    )
    patch(
        'ISIL/Instruction.cs',
        [
            (
                '    public int Index;',
                '''    public int Index;
    public bool FusionVirtual;
    public bool FusionTail;''',
            ),
            (
                '            case OpCode.CheckEqual:',
                '\n'.join(
                    '            case OpCode.' + p + ':' for p in [*predicates, *binary, 'ProductHigh32']
                )
                + '\n            case OpCode.CheckEqual:',
            ),
            (
                '            OpCode.CheckEqual or OpCode.CheckGreater or OpCode.CheckLess',
                '            '
                + ' or '.join('OpCode.' + p for p in predicates)
                + '\n                or OpCode.CheckEqual or OpCode.CheckGreater or OpCode.CheckLess',
            ),
            (
                'case OpCode.Negate:',
                'case OpCode.Negate:\n' + '\n'.join(f'            case OpCode.{k}:' for k in ops),
            ),
            (
                'or OpCode.ShiftStack or OpCode.Not or OpCode.Negate',
                'or OpCode.ShiftStack or OpCode.Not or OpCode.Negate\n                '
                + ' '.join('or OpCode.' + k for k in unary),
            ),
            (
                '            OpCode.Add or OpCode.Subtract or OpCode.Multiply',
                '            OpCode.Add or OpCode.Subtract or OpCode.Multiply '
                + ' '.join('or OpCode.' + k for k in binary),
            ),
        ],
    )
    patch(
        'InstructionSets/X86InstructionSet.cs',
        [
            (
                'var methodEnd = instruction.IP + (ulong)context.RawBytes.Length;',
                'var methodEnd = context.UnderlyingPointer + (ulong)context.RawBytes.Length;',
            ),
            (
                'if (jumpTarget < methodStart || jumpTarget > methodEnd)',
                'if (jumpTarget < methodStart || jumpTarget >= methodEnd)',
            ),
            # ResolveForManaged returns stack offsets relative to the start
            # of the overflow arguments. The Win64 caller reserves 32 bytes
            # of shadow space. At entry the return address adds another 8.
            (
                'return CallingConventions.ResolveForManaged(context).ToList();',
                '''return CallingConventions.ResolveForManaged(context).Select(p =>
            p is ISIL.StackOffset slot ? new ISIL.StackOffset(40 + slot.Offset) : p).ToList();''',
            ),
            *[
                (
                    f'call.AddOperands(CallingConventions.ResolveForManaged({target}));',
                    f'''call.AddOperands(CallingConventions.ResolveForManaged({target}).Select(p =>
                            p is ISIL.StackOffset slot ? new ISIL.StackOffset(32 + slot.Offset) : p).ToArray());''',
                )
                for target in ('possibleMethods[0]', 'ctx')
            ],
            (
                '            case Mnemonic.Shr: // unsigned shift',
                '''            case Mnemonic.Shr:
            {
                int width = instruction.Op0Kind == OpKind.Register ? instruction.Op0Register.GetSize() : instruction.MemorySize.GetSize();
                if (width != 4 && width != 8) goto default;
                Add(instruction.IP, width == 4 ? ISIL.OpCode.Shr32 : ISIL.OpCode.Shr64,
                    ConvertOperand(instruction, 0), ConvertOperand(instruction, 0), ConvertOperand(instruction, 1));
                break;
            }''',
            ),
            (
                '                        case 4: // Op0 * EAX -> EDX:EAX\n\n                            break;',
                '''                        case 4: // Signed EDX:EAX. Read both inputs before overwriting either register.
                        {
                            var product = new ISIL.Register(null, "TMP_PRODUCT");
                            var eax = new ISIL.Register(null, X86Utils.GetRegisterName(Register.RAX));
                            var edx = new ISIL.Register(null, X86Utils.GetRegisterName(Register.RDX));
                            Add(instruction.IP, ISIL.OpCode.Product32, product, eax, ConvertOperand(instruction, 0));
                            Add(instruction.IP, ISIL.OpCode.ProductHigh32, edx, product);
                            Add(instruction.IP, ISIL.OpCode.ToI4, eax, product);
                            return;
                        }''',
            ),
            (
                '                AddCompareInstruction(instruction.IP, ConvertOperand(instruction, 0), ConvertScalarFloatOperand(instruction, 1, true, context));',
                '''            case Mnemonic.Comisd:
            case Mnemonic.Ucomisd:
            {
                var single = instruction.Mnemonic is Mnemonic.Comiss or Mnemonic.Ucomiss;
                var lhs = ConvertOperand(instruction, 0);
                var rhs = ConvertScalarFloatOperand(instruction, 1, single, context);
                Add(instruction.IP, ISIL.OpCode.Move, new ISIL.Register(null, "OF"), Imm(0));
                Add(instruction.IP, ISIL.OpCode.Move, new ISIL.Register(null, "SF"), Imm(0));
                Add(instruction.IP, ISIL.OpCode.FloatLessOrUnordered, new ISIL.Register(null, "CF"), lhs, rhs);
                Add(instruction.IP, ISIL.OpCode.FloatEqualOrUnordered, new ISIL.Register(null, "ZF"), lhs, rhs);
                Add(instruction.IP, ISIL.OpCode.FloatUnordered, new ISIL.Register(null, "PF"), lhs, rhs);
            }''',
            ),
            (
                '            case Mnemonic.Je:',
                '''            case Mnemonic.Ja when instructions.LastOrDefault()?.OpCode == ISIL.OpCode.FloatUnordered:
            case Mnemonic.Jbe when instructions.LastOrDefault()?.OpCode == ISIL.OpCode.FloatUnordered:
            case Mnemonic.Jb when instructions.LastOrDefault()?.OpCode == ISIL.OpCode.FloatUnordered:
            case Mnemonic.Jae when instructions.LastOrDefault()?.OpCode == ISIL.OpCode.FloatUnordered:
            {
                // Floating-point Jcc tests CF/ZF, never the signed SF/OF pair.
                var cf = new ISIL.Register(null, "CF");
                var zf = new ISIL.Register(null, "ZF");
                var both = new ISIL.Register(null, "TEMP");
                var inverted = new ISIL.Register(null, "TEMP2");
                var flags = cf;
                if (instruction.Mnemonic is Mnemonic.Ja or Mnemonic.Jbe)
                {
                    Add(instruction.IP, ISIL.OpCode.Or, both, cf, zf);
                    flags = both;
                }
                if (instruction.Mnemonic is Mnemonic.Ja or Mnemonic.Jae)
                {
                    Add(instruction.IP, ISIL.OpCode.CheckEqual, inverted, flags, Imm(0));
                    flags = inverted;
                }
                Add(instruction.IP, ISIL.OpCode.ConditionalJump, Imm(instruction.NearBranchTarget), flags);
                break;
            }
            case Mnemonic.Jp:
            case Mnemonic.Jnp:
                // Integer parity has different semantics. Do not infer it from the prior integer comparison.
                if (instructions.Count == 0 || instructions[^1].OpCode != ISIL.OpCode.FloatUnordered) goto default;
                var parity = new ISIL.Register(null, "PF");
                var conditionPF = new ISIL.Register(null, "TEMP");
                if (instruction.Mnemonic == Mnemonic.Jnp)
                    Add(instruction.IP, ISIL.OpCode.Not, conditionPF, parity);
                Add(instruction.IP, ISIL.OpCode.ConditionalJump, Imm(instruction.NearBranchTarget),
                    instruction.Mnemonic == Mnemonic.Jnp ? conditionPF : parity);
                break;
            case Mnemonic.Je:''',
            ),
            ('            case Mnemonic.Cvttsd2si: // same, but double to integer\n', ''),
            (
                '            case Mnemonic.Movss: // scalar single',
                '''            case Mnemonic.Cvttss2si:
            case Mnemonic.Cvttsd2si:
                Add(instruction.IP, instruction.Op0Register.GetSize() == 8 ? ISIL.OpCode.ToI8 : ISIL.OpCode.ToI4,
                    ConvertOperand(instruction, 0), ConvertScalarFloatOperand(instruction, 1, instruction.Mnemonic == Mnemonic.Cvttss2si, context));
                break;
            case Mnemonic.Cvtsi2ss:
            case Mnemonic.Cvtsi2sd:
                Add(instruction.IP, instruction.Mnemonic == Mnemonic.Cvtsi2ss ? ISIL.OpCode.ToR4 : ISIL.OpCode.ToR8,
                    ConvertOperand(instruction, 0), ConvertOperand(instruction, 1));
                break;
            case Mnemonic.Cvtss2sd:
            case Mnemonic.Cvtsd2ss:
                Add(instruction.IP, instruction.Mnemonic == Mnemonic.Cvtss2sd ? ISIL.OpCode.ToR8 : ISIL.OpCode.ToR4,
                    ConvertOperand(instruction, 0), ConvertScalarFloatOperand(instruction, 1, instruction.Mnemonic == Mnemonic.Cvtss2sd, context));
                break;
            case Mnemonic.Movss: // scalar single''',
            ),
        ],
    )
    key = '                case OpCode.Move:\n                    changed |= PropagateMove'
    patch(
        'Analysis/LocalVariables.cs',
        [
            (
                'if (instruction.OpCode is < OpCode.CheckEqual or > OpCode.CheckLessOrEqual)',
                'if (instruction.OpCode is (< OpCode.CheckEqual or > OpCode.CheckLessOrEqual) and not (OpCode.FloatLessOrUnordered or OpCode.FloatEqualOrUnordered or OpCode.FloatUnordered))',
            ),
            (
                key,
                ''.join(
                    f'''                case OpCode.{k}:
                    if (instruction.Destination is LocalVariable {{ Type: null }} dest{k})
                    {{
                        dest{k}.Type = method.AppContext.SystemTypes.System{t}Type;
                        changed = true;
                    }}
                    break;
'''
                    for k, t in {**unary, **binary}.items()
                )
                + key,
            ),
        ],
    )
    # Compute constructor pairs before emission so the result doesn't depend
    # on whether the CFG enumerates the allocation block or the call block first.
    key = '        Dictionary<Instruction, List<CilInstruction>> instructionMap = [];'
    patch(
        'IlGenerator.cs',
        [
            (
                '                instructions.Add(CilOpCodes.Call, typeFromHandle);',
                '''                if (expectedType?.FullName != "System.RuntimeTypeHandle")
                    instructions.Add(CilOpCodes.Call, typeFromHandle);''',
            ),
            (
                '            case OpCode.Box:',
                '''            case OpCode.CheckReference or OpCode.CastReference
                when instruction.Operands is [var dest, TypeAnalysisContext targetType, var sourceRef]:
                LoadOperand(sourceRef, method, locals, writeLine);
                instructions.Add(instruction.OpCode == OpCode.CheckReference ? CilOpCodes.Isinst : CilOpCodes.Castclass,
                    targetType.ToTypeSignature().ToTypeDefOrRef());
                StoreToOperand(dest, method, locals, writeLine);
                break;
            case OpCode.UnboxValue when instruction.Operands is [var dst, TypeAnalysisContext valueType, var boxedObject]:
                LoadOperand(boxedObject, method, locals, writeLine);
                instructions.Add(CilOpCodes.Unbox_Any, valueType.ToTypeSignature().ToTypeDefOrRef());
                StoreToOperand(dst, method, locals, writeLine);
                break;
            case OpCode.DisposeEnumerator when instruction.Operands is [MethodAnalysisContext dispose, LocalVariable enumerator]:
            {
                var disposableType = dispose.DeclaringType!.ToTypeSignature();
                var disposable = new CilLocalVariable(disposableType);
                body.LocalVariables.Add(disposable);
                var done = new CilInstruction(CilOpCodes.Nop);
                LoadLocal(enumerator, method, locals);
                instructions.Add(CilOpCodes.Isinst, disposableType.ToTypeDefOrRef());
                instructions.Add(CilOpCodes.Stloc, disposable);
                instructions.Add(CilOpCodes.Ldloc, disposable);
                instructions.Add(CilOpCodes.Brfalse, new CilInstructionLabel(done));
                instructions.Add(CilOpCodes.Ldloc, disposable);
                instructions.Add(CilOpCodes.Callvirt, dispose.ToMethodDescriptor());
                instructions.Add(done);
                break;
            }
            case OpCode.Box:''',
            ),
            (
                '            case OpCode.NewArr:',
                '''            case OpCode.NewArr when instruction.Operands is
                [var resultArray, ArrayTypeAnalysisContext { Rank: 2 } matrix, var dim0, var dim1]:
            {
                var int32 = module.CorLibTypeFactory.Int32;
                var sig = MethodSignature.CreateInstance(module.CorLibTypeFactory.Void, [int32, int32]);
                LoadOperand(dim0, method, locals, writeLine);
                LoadOperand(dim1, method, locals, writeLine);
                instructions.Add(CilOpCodes.Newobj, matrix.ToTypeSignature().ToTypeDefOrRef().CreateMemberReference(".ctor", sig));
                StoreToOperand(resultArray, method, locals, writeLine);
                break;
            }
            case OpCode.GetRectangular when instruction.Operands is
                [var targetCell, LocalVariable { Type: ArrayTypeAnalysisContext { Rank: 2 } arrayType } grid, var row, var column]:
            {
                var int32 = module.CorLibTypeFactory.Int32;
                var sig = MethodSignature.CreateInstance(arrayType.ElementType.ToTypeSignature(), [int32, int32]);
                LoadLocal(grid, method, locals);
                LoadOperand(row, method, locals, writeLine);
                LoadOperand(column, method, locals, writeLine);
                instructions.Add(CilOpCodes.Call, arrayType.ToTypeSignature().ToTypeDefOrRef().CreateMemberReference("Get", sig));
                StoreToOperand(targetCell, method, locals, writeLine);
                break;
            }
            case OpCode.NewArr:''',
            ),
            (
                '            case OpCode.Interrupt:',
                '''            case OpCode.Product32:
                for (int index = 1; index <= 2; ++index)
                {
                    LoadOperand(instruction.Operands[index], method, locals, writeLine);
                    instructions.Add(CilOpCodes.Conv_I4);
                    instructions.Add(CilOpCodes.Conv_I8);
                }
                instructions.Add(CilOpCodes.Mul);
                StoreToOperand(instruction.Operands[0], method, locals, writeLine);
                break;
            case OpCode.ProductHigh32:
                LoadOperand(instruction.Operands[1], method, locals, writeLine);
                instructions.Add(CilOpCodes.Ldc_I4, 32);
                instructions.Add(CilOpCodes.Shr);
                instructions.Add(CilOpCodes.Conv_I4);
                StoreToOperand(instruction.Operands[0], method, locals, writeLine);
                break;
            case OpCode.Shr32:
            case OpCode.Shr64:
                LoadOperand(instruction.Operands[1], method, locals, writeLine);
                instructions.Add(instruction.OpCode == OpCode.Shr32 ? CilOpCodes.Conv_I4 : CilOpCodes.Conv_I8);
                LoadOperand(instruction.Operands[2], method, locals, writeLine);
                instructions.Add(CilOpCodes.Conv_I4);
                instructions.Add(CilOpCodes.Shr_Un);
                StoreToOperand(instruction.Operands[0], method, locals, writeLine);
                break;
            case OpCode.Interrupt:''',
            ),
            (
                '                LoadOperand(instruction.Operands[1], method, locals, writeLine, DestinationType(instruction.Operands[0]));',
                '''                var destinationType = DestinationType(instruction.Operands[0]);
                var moved = instruction.Operands[1];
                LoadOperand(moved, method, locals, writeLine, destinationType);
                if (destinationType?.FullName is "System.Single" or "System.Double"
                    && (moved is Immediate || OperandType(moved)?.FullName is "System.Int32" or "System.Int64"))
                    instructions.Add(destinationType.FullName == "System.Single" ? CilOpCodes.Conv_R4 : CilOpCodes.Conv_R8);''',
            ),
            (
                '                    LoadOperand(instruction.Operands[2], method, locals, writeLine);',
                '''                    var compareAs = instruction.OpCode is OpCode.CheckEqual or OpCode.CheckNotEqual
                        ? OperandType(instruction.Operands[1]) : null;
                    LoadOperand(instruction.Operands[2], method, locals, writeLine, compareAs);''',
            ),
            (
                '                        LoadLocal(field.Local, method, locals);\n\n                    LoadOperand',
                '''                    {
                        LoadLocal(field.Local, method, locals);
                        if (field.Container != null)
                            instructions.Add(CilOpCodes.Ldflda, field.Container.ToFieldDescriptor());
                    }

                    LoadOperand''',
            ),
            *[
                (
                    f'                LoadLocal(field.Local, method, locals);\n                instructions.Add(CilOpCodes.{op}',
                    f'''                LoadLocal(field.Local, method, locals);
                if (field.Container != null)
                    instructions.Add(CilOpCodes.Ldflda, field.Container.ToFieldDescriptor());
                instructions.Add(CilOpCodes.{op}''',
                )
                for op in ('Ldfld', 'Ldloc, scratch')
            ],
            (
                '                instructions.Add(CilOpCodes.Ldfld, field.Field.ToFieldDescriptor());',
                '''                if (field.Container == null && field.Field.Name == "_size" &&
                    field.Local.Type is GenericInstanceTypeAnalysisContext collection &&
                    collection.GenericType.FullName is "System.Collections.Generic.Stack`1" or
                        "System.Collections.Generic.List`1" or "System.Collections.Generic.Queue`1" &&
                    collection.GenericType.Methods.SingleOrDefault(m => m.Name == "get_Count" &&
                        m.Parameters.Count == 0 && m.ReturnType.FullName == "System.Int32") is { } countGetter)
                {
                    var getter = new ConcreteGenericMethodAnalysisContext(countGetter, collection.GenericArguments, []);
                    instructions.Add(CilOpCodes.Callvirt, getter.ToMethodDescriptor());
                }
                else instructions.Add(CilOpCodes.Ldfld, field.Field.ToFieldDescriptor());''',
            ),
            (
                '                instructions.Add(CilOpCodes.Call, importedMethod);',
                '''                instructions.Add(instruction.FusionVirtual || targetMethod.DeclaringType?.IsInterface == true && !targetMethod.IsStatic
                    ? CilOpCodes.Callvirt : CilOpCodes.Call, importedMethod);''',
            ),
            (
                '                break;\n\n            case OpCode.IndirectCall:',
                '''                if (instruction.FusionTail) instructions.Add(CilOpCodes.Ret);
                break;

            case OpCode.IndirectCall:''',
            ),
            (
                '            case OpCode.Invalid:',
                '''            case OpCode.FloatUnordered:
            case OpCode.FloatLessOrUnordered:
            case OpCode.FloatEqualOrUnordered:
            {
                // x86 COMIS* sets all three flags on unordered operands.
                void LoadReal(int n)
                {
                    LoadOperand(instruction.Operands[n], method, locals, writeLine);
                    instructions.Add(CilOpCodes.Conv_R8);
                }
                if (instruction.OpCode == OpCode.FloatUnordered)
                {
                    LoadReal(1);
                    instructions.Add(CilOpCodes.Dup);
                    instructions.Add(CilOpCodes.Ceq);
                    LoadReal(2);
                    instructions.Add(CilOpCodes.Dup);
                    instructions.Add(CilOpCodes.Ceq);
                    instructions.Add(CilOpCodes.And);
                    instructions.Add(CilOpCodes.Ldc_I4_0);
                    instructions.Add(CilOpCodes.Ceq);
                }
                else if (instruction.OpCode == OpCode.FloatLessOrUnordered)
                {
                    LoadReal(1);
                    LoadReal(2);
                    instructions.Add(CilOpCodes.Clt_Un);
                }
                else
                {
                    LoadReal(1);
                    LoadReal(2);
                    instructions.Add(CilOpCodes.Clt);
                    LoadReal(1);
                    LoadReal(2);
                    instructions.Add(CilOpCodes.Cgt);
                    instructions.Add(CilOpCodes.Or);
                    instructions.Add(CilOpCodes.Ldc_I4_0);
                    instructions.Add(CilOpCodes.Ceq);
                }
                StoreToOperand(instruction.Operands[0], method, locals, writeLine);
                break;
            }
            case OpCode.Invalid:''',
            ),
            (
                '            case Immediate { Value: >= int.MinValue and <= int.MaxValue } immediate:',
                '''            case Immediate { Value: > int.MaxValue and <= uint.MaxValue } raw32
                    when expectedType?.FullName is "System.Int32" or "System.UInt32" ||
                        (expectedType?.IsEnumType == true && expectedType.EnumUnderlyingType?.FullName is "System.Int32" or "System.UInt32"):
                instructions.Add(CilOpCodes.Ldc_I4, unchecked((int)raw32.Value));
                break;
            case Immediate bits64 when expectedType?.FullName is "System.Int64" or "System.UInt64":
                instructions.Add(CilOpCodes.Ldc_I8, bits64.Value);
                break;
            case Immediate { Value: >= int.MinValue and <= int.MaxValue } immediate:''',
            ),
            (
                '                        LoadOperand(instruction.Operands[callParamIndex + i], method, locals, writeLine, parameterType);',
                '''                    {
                        var arg = instruction.Operands[callParamIndex + i];
                        // Win64 may pass a struct by address even when the CIL
                        // parameter is by value. Never change ref/out or this.
                        if (arg is AddressOf { Target: LocalVariable value } && parameterType.IsValueType
                            && parameterType is not ByRefTypeAnalysisContext && value.Type == parameterType)
                            arg = value;
                        LoadOperand(arg, method, locals, writeLine, parameterType);
                    }''',
            ),
            (
                '                        PushDefaultOf(parameterType, instructions);',
                '''                    {
                        context.AddWarning($"Missing argument {i} of {targetMethod.FullName}");
                        PushDefaultOf(parameterType, instructions);
                    }''',
            ),
            (
                '                    instructions.Add(CilOpCodes.Newobj, parameterlessCtor.ToMethodDescriptor());',
                '''                    context.AddWarning($"Unconfirmed constructor for {allocatedType.FullName}");
                    instructions.Add(CilOpCodes.Newobj, parameterlessCtor.ToMethodDescriptor());''',
            ),
            *[
                (
                    '                else\n                    instructions.Add(CilOpCodes.Ldnull);\n\n'
                    + following,
                    '''                else
                {
                    context.AddWarning($"Unresolved operand for {instruction.OpCode}");
                    instructions.Add(CilOpCodes.Ldnull);
                }

'''
                    + following,
                )
                for following in (
                    '                StoreToOperand(instruction.Operands[0], method, locals, writeLine);\n                break;\n\n            case OpCode.Newobj:',
                    '                StoreToOperand(instruction.Operands[0], method, locals, writeLine);\n                break;\n\n            case OpCode.Throw:',
                    '                instructions.Add(CilOpCodes.Throw);',
                )
            ],
            (
                '                    instructions.Add(CilOpCodes.Ldnull); // ret still pops a value even if we lost track of it',
                '''                {
                    context.AddWarning("Missing non-void return value");
                    instructions.Add(CilOpCodes.Ldnull);
                }''',
            ),
            (
                '                    instructions.Add(CilOpCodes.Ldnull);\n                    StoreToOperand(instruction.Operands[0], method, locals, writeLine);',
                '''                    context.AddWarning($"Missing constructor for {instruction}");
                    instructions.Add(CilOpCodes.Ldnull);
                    StoreToOperand(instruction.Operands[0], method, locals, writeLine);''',
            ),
            (
                key,
                '''        var fusedCalls = new HashSet<Instruction>();
        foreach (var alloc in context.ControlFlowGraph.Instructions)
            if (alloc.OpCode == OpCode.Newobj && FindConstructorCall(context, alloc) is { } call)
                fusedCalls.Add(call);
'''
                + key,
            ),
            (
                '                var generated = GenerateInstructions(instruction, context, definition, locals, writeLine);',
                '''                List<CilInstruction> generated;
                if (fusedCalls.Contains(instruction))
                {
                    var nop = new CilInstruction(CilOpCodes.Nop);
                    body.Instructions.Add(nop);
                    generated = [nop];
                }
                else generated = GenerateInstructions(instruction, context, definition, locals, writeLine);''',
            ),
            (
                '                    constructorCall.OpCode = OpCode.Nop;\n                    constructorCall.SetOperands();',
                '',
            ),
            (
                '            case OpCode.NotImplemented:',
                ''.join(
                    f'''            case OpCode.{k}:
                LoadOperand(instruction.Operands[1], method, locals, writeLine);
                instructions.Add(CilOpCodes.Conv_{k[2:]});
                StoreToOperand(instruction.Operands[0], method, locals, writeLine);
                break;
'''
                    for k in ops
                )
                + '            case OpCode.NotImplemented:',
            ),
        ],
    )
