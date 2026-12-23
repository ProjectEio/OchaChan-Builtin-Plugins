using Cpp2IL.Core.ISIL;
using Cpp2IL.Core.Graphs;
using Cpp2IL.Core.Model.Contexts;

// Compare inlined regions with methods from the very same image. Never
// synthesize their effects. Leave a nonmatching region for normal diagnostics.
static class Inlined
{
    static MethodAnalysisContext? loop;
    static MethodAnalysisContext? initializer;
    static string[] loopShape = [];
    static string[] initShape = [];
    static readonly Dictionary<string, (MethodAnalysisContext Method, string[] Shape)> factories = [];

    static string CopyKey(Instruction i)
    {
        if (i.Operands is [FieldReference output, FieldReference input])
            return $"{output.Field.DeclaringType.FullName}.{output.Field.Name} <- {input.Field.DeclaringType.FullName}.{input.Field.Name}";
        if (i.OpCode == OpCode.CallVoid &&
            i.Operands is [Immediate address, LocalVariable { Type: { } type }, Immediate { Value: 0 }, ..] &&
            type.Methods.SingleOrDefault(m => m.Name == ".ctor" && !m.IsStatic && m.Parameters.Count == 0 &&
                (m.UnderlyingPointer == address.UnsignedValue || UnityCalls.IsConstructorThunk(m, address.UnsignedValue))) is { } ctor)
            return "call " + ctor.FullName;
        return Key(i);
    }

    static Instruction[] Code(MethodAnalysisContext m) => m.ControlFlowGraph!.Instructions
        .Where(i => i.OpCode is not (OpCode.Return or OpCode.Jump or OpCode.Nop))
        .OrderBy(i => i.Index).ToArray();

    static string Key(Instruction i) => i.OpCode switch
    {
        OpCode.Move when i.Operands[0] is FieldReference f => "write " + f.Field.Name,
        OpCode.Move when i.Operands[1] is FieldReference f => "read " + f.Field.Name,
        OpCode.CallVoid when i.Operands[0] is MethodAnalysisContext m => "call " + m.FullName,
        OpCode.Newobj when i.Operands[1] is TypeAnalysisContext t => "new " + t.FullName,
        OpCode.CheckLessOrEqual when i.Operands[1] is FieldReference f && i.Operands[2] is Immediate n =>
            $"check {f.Field.Name} {n.Value}",
        _ => i.OpCode.ToString()
    };

    public static void Prepare(ApplicationAnalysisContext app)
    {
        _ = app.GetOrCreateKeyFunctionAddresses();
        var game = app.GetAssemblyByName("Assembly-CSharp")!;
        foreach (string name in new[] { "PlantDataAsset", "ZombieDataAsset" })
        {
            var create = game.GetTypeByFullName(name)?.Methods.SingleOrDefault(m =>
                m.Name == "CreateRuntimeData" && !m.IsStatic && !m.IsVoid && m.Parameters.Count == 0);
            if (create == null) continue;
            create.Analyze();
            var body = create.ControlFlowGraph!.Instructions.Where(i => i.Index >= 0).OrderBy(i => i.Index)
                .TakeWhile(i => i.OpCode != OpCode.Return)
                .Where(i => i.OpCode is OpCode.Call or OpCode.Newobj or OpCode.CallVoid or OpCode.Move);
            factories[name] = (create, body.Select(CopyKey).ToArray());
        }
        loop = game.GetTypeByFullName("UIResourcesLoader")?.Methods.SingleOrDefault(m =>
            m.Name == "PopAll" && m.IsVoid && m.Parameters.Count == 0 && !m.IsStatic);
        initializer = game.GetTypeByFullName("CustomIZManager")?.Methods.SingleOrDefault(m =>
            m.Name == ".ctor" && m.Parameters.Count == 1 && m.Parameters[0].ParameterType.FullName == "System.String");
        if (loop != null)
        {
            loop.Analyze();
            loopShape = Code(loop).Select(Key).ToArray();
        }
        if (initializer != null)
        {
            initializer.Analyze();
            initShape = Code(initializer).Select(Key).ToArray();
        }
    }

    static void Clear(Instruction ins)
    {
        ins.OpCode = OpCode.Nop;
        ins.SetOperands();
    }

    // The original x64 CFG retains fall-through edges after non-returning
    // raise helpers. Phi elimination may copy ordinary register values into
    // their unreachable successors. Remove only compiler-generated moves
    // whose destination is never read on a reachable path.
    public static void RemoveUnusedMerges(MethodAnalysisContext m, List<string> changes)
    {
        var graph = m.ControlFlowGraph!;
        var seen = new HashSet<Block>();
        var todo = new Stack<Block>();
        var reads = new HashSet<LocalVariable>();
        void Read(IOperand? operand)
        {
            switch (operand)
            {
                case LocalVariable local: reads.Add(local); break;
                case FieldReference field: reads.Add(field.Local); break;
                case ArrayAccess a: reads.Add(a.Array); Read(a.Index); break;
                case ArrayLength len: reads.Add(len.Array); break;
                case AddressOf address: Read(address.Target); break;
                case MemoryOperand mem: Read(mem.Base); Read(mem.Index); break;
            }
        }
        todo.Push(graph.EntryBlock);
        while (todo.TryPop(out var block))
        {
            if (!seen.Add(block)) continue;
            foreach (var ins in block.Instructions)
            {
                for (int n = 0; n < ins.Operands.Count; ++n)
                    if (n != 0 || ins.OpCode != OpCode.Move || ins.Operands[n] is not LocalVariable)
                        Read(ins.Operands[n]);
                if (ins.OpCode is OpCode.Throw or OpCode.Return) break;
            }
            if (block.Instructions.Any(i => i.OpCode is OpCode.Throw or OpCode.Return)) continue;
            foreach (var next in block.Successors) todo.Push(next);
        }
        int count = 0;
        // A disconnected native finally landing pad can be mistaken for a
        // throw of the address of the enumerator. Never suppress a live one.
        foreach (var block in graph.Blocks)
        {
            bool dead = !seen.Contains(block);
            foreach (var ins in block.Instructions)
            {
                if (dead && ins is { OpCode: OpCode.Throw, Operands: [var target] } &&
                    (target is AddressOf pointer ? pointer.Target : target) is LocalVariable
                        { Type: GenericInstanceTypeAnalysisContext iterator } &&
                    iterator.GenericType.Name.StartsWith("Enumerator", StringComparison.Ordinal) &&
                    !graph.Instructions.Any(i => i.OpCode is OpCode.Jump or OpCode.ConditionalJump &&
                        ReferenceEquals(i.Operands[0], ins))) Clear(ins);
                if (ins.OpCode is OpCode.Throw or OpCode.Return) dead = true;
            }
        }
        foreach (var ins in graph.Instructions)
            if (ins is { Index: -1, OpCode: OpCode.Move, Operands: [LocalVariable dest, _] } &&
                !dest.IsReturn && !dest.IsThis && !reads.Contains(dest))
            {
                Clear(ins);
                count++;
            }
        if (count != 0) changes.Add($"removed {count} unobserved SSA copies");
    }

    // The two managers contain an inlined copy of their asset's factory.
    // Use its own copy order, field identities and constructor as the pattern.
    public static void RecoverAssetFactory(MethodAnalysisContext m, List<string> changes)
    {
        if (m.Rva is not (0x774D10 or 0x77AC50)) return;
        var graph = m.ControlFlowGraph!;
        var seq = graph.Instructions.Where(i => i.Index >= 0).OrderBy(i => i.Index).ToArray();
        var first = Array.FindIndex(seq, i => i.OpCode == OpCode.CheckEqual &&
            i.Operands is [_, FieldReference { Field.Name: "data" }, Immediate { Value: 0 }]);
        if (first < 0 || seq[first].Operands[1] is not FieldReference source ||
            !factories.TryGetValue(source.Field.DeclaringType.FullName, out var template) ||
            source.Local.Type != template.Method.DeclaringType || template.Shape.Length < 6) return;
        int end = Array.FindIndex(seq, first, i => i.OpCode == OpCode.Move &&
            i.Operands[0] is FieldReference && CopyKey(i) == template.Shape[^1]);
        if (end <= first || end + 1 >= seq.Length) return;
        var region = seq[first..(end + 1)];
        if (region.Any(i => i.OpCode is not (OpCode.Call or OpCode.Newobj or OpCode.CallVoid or OpCode.Move or
            OpCode.CheckEqual or OpCode.ConditionalJump))) return;
        var copy = region.Where(i => i.OpCode is not (OpCode.CheckEqual or OpCode.ConditionalJump)).ToArray();
        if (!copy.Select(CopyKey).SequenceEqual(template.Shape) ||
            copy[0].Operands[0] is not LocalVariable record || record.Type != template.Method.ReturnType ||
            copy[2].Operands[1] is not LocalVariable kind ||
            copy[3].Operands is not [FieldReference id, var written] || id.Local != record || written != kind ||
            copy.Skip(4).Any(i => i.Operands[0] is FieldReference dst ? dst.Local != record :
                i.Operands[1] is not FieldReference data || data.Local != source.Local || data.Field != source.Field))
            return;
        var check = seq.SingleOrDefault(i => i.OpCode == OpCode.CheckEqual &&
            i.Operands is [_, FieldReference { Field.Name: "hasStats" } flag, Immediate { Value: 0 }] &&
            flag.Local == source.Local);
        var getter = source.Field.DeclaringType.Methods.SingleOrDefault(g => g.Name == "get_HasStats" &&
            !g.IsStatic && g.Parameters.Count == 0 && g.ReturnType.FullName == "System.Boolean" && g.Rva == 0x40A290);
        if (check == null || getter == null || check.Operands[1] is not FieldReference { Field.Offset: 0x18 }) return;
        var stats = new LocalVariable("hasStats", new Register(null, "TEMP_STATS"), getter.ReturnType);
        var block = graph.Blocks.Single(b => b.Instructions.Contains(check));
        block.Instructions.Insert(block.Instructions.IndexOf(check), new Instruction(-1, OpCode.Call, getter, stats, source.Local));
        check.SetOperand(1, stats);
        region[0].OpCode = OpCode.Call;
        region[0].SetOperands(template.Method, record, source.Local);
        var start = graph.Blocks.Single(b => b.Instructions.Contains(region[0]));
        start.Instructions.Insert(start.Instructions.IndexOf(region[0]) + 1, new Instruction(-1, OpCode.Move, kind, id));
        region[1].OpCode = OpCode.Jump;
        region[1].SetOperands(seq[end + 1]);
        foreach (var ins in region.Skip(2)) Clear(ins);
        changes.Add($"matched inlined {template.Method.FullName} and {getter.FullName}");
    }

    static ConcreteGenericMethodAnalysisContext? Getter(GenericInstanceTypeAnalysisContext owner, string name)
    {
        var method = owner.GenericType.Methods.SingleOrDefault(g => g.Name == name && !g.IsStatic &&
            g.Parameters.Count == 0 && !g.IsVoid);
        return method == null ? null : new(method, owner.GenericArguments, []);
    }

    // Recognize the exact native metadata-init sequences that survive
    // Cpp2IL's general guard pass. Every address must feed the runtime
    // metadata helper and the byte written at the end must be the tested one.
    static void RecoverMetadataGuard(MethodAnalysisContext m, int start, int end, List<string> changes)
    {
        var bytes = m.RawBytes.ToArray();
        int pos = start - (int)m.Rva;
        if (pos < 0 || end - (int)m.Rva > bytes.Length || end <= start) return;
        var decoder = Iced.Intel.Decoder.Create(64, bytes[pos..(end - (int)m.Rva)]);
        const ulong imageBase = 0x180000000;
        decoder.IP = imageBase + (uint)start;
        bool loading = true;
        int calls = 0;
        long flag = 0;
        while (decoder.IP < imageBase + (uint)end)
        {
            var ins = decoder.Decode();
            if (ins.IsInvalid) return;
            if (decoder.IP == imageBase + (uint)end)
            {
                if (ins.Mnemonic != Iced.Intel.Mnemonic.Mov || !ins.IsIPRelativeMemoryOperand ||
                    ins.Op1Kind != Iced.Intel.OpKind.Immediate8 || ins.Immediate8 != 1 || !loading || calls < 1) return;
                flag = (long)ins.IPRelativeMemoryAddress;
                break;
            }
            if (loading && ins.Mnemonic == Iced.Intel.Mnemonic.Lea && ins.Op0Register == Iced.Intel.Register.RCX &&
                ins.IsIPRelativeMemoryOperand) loading = false;
            else if (!loading && ins.Mnemonic == Iced.Intel.Mnemonic.Call && ins.NearBranchTarget == 0x18036FA60)
            {
                loading = true;
                calls++;
            }
            else return;
        }
        var all = m.ControlFlowGraph!.Instructions;
        var test = all.SingleOrDefault(i => i.OpCode == OpCode.CheckNotEqual &&
            i.Operands is [_, MemoryOperand { IsConstant: true } address, Immediate { Value: 0 }] && address.Addend == flag);
        var store = all.SingleOrDefault(i => i.OpCode == OpCode.Move &&
            i.Operands is [MemoryOperand { IsConstant: true } address, Immediate { Value: 1 }] && address.Addend == flag);
        if (test == null || store == null || flag == 0 || all.SingleOrDefault(i => i.OpCode == OpCode.ConditionalJump &&
                i.Operands[1] == test.Operands[0]) is not { } branch) return;
        var join = branch.Operands[0];
        branch.OpCode = OpCode.Jump;
        branch.SetOperands(join);
        Clear(test);
        Clear(store);
        changes.Add($"resolved {calls} metadata handles for guard {flag:X}");
    }

    public static void RecoverSkinLoading(MethodAnalysisContext m, List<string> changes)
    {
        if (m.Rva == 0xD01C70 && m.FullName == "Core.Lawnf::GetDict")
            RecoverResourceDictionary(m, changes);
        if (m.Rva == 0x793020 && m.FullName == "ResourcesManager::LoadSkin")
            RecoverMetadataGuard(m, 0x79303A, 0x793191, changes);
        if (m.Rva == 0x786FC0)
        {
            RecoverMetadataGuard(m, 0x786FDF, 0x787076, changes);
            RecoverGraveLoop(m, changes);
        }
        if (m.Rva != 0x7874A0 || m.FullName != "ResourcesManager::LoadNormalSkin") return;
        RecoverMetadataGuard(m, 0x792687, 0x7926CA, changes);
        RecoverMetadataGuard(m, 0x79275A, 0x792791, changes);
        var graph = m.ControlFlowGraph!;
        var code = graph.Instructions.ToArray();
        Instruction? At(int index) => code.SingleOrDefault(i => i.Index == index);
        // The native array cursor and loop counter advance together. Read the
        // element at the original bounds-checked position on every iteration.
        if (At(7722) is not { OpCode: OpCode.Add, Operands: [var ptr, LocalVariable
            { Type: SzArrayTypeAnalysisContext { ElementType: { FullName: "NewTravel.PlantType" } element } } array,
            Immediate { Value: 32 }] } begin ||
            At(7735) is not { OpCode: OpCode.CheckGreaterOrEqual, Operands: [_, _, ArrayLength len] } || len.Array != array ||
            At(7753) is not { OpCode: OpCode.Box, Operands: [_, var boxed, AddressOf { Target: LocalVariable raw }] } box ||
            boxed != element || At(7815) is not { OpCode: OpCode.Add, Operands: [LocalVariable index, var counter, Immediate { Value: 1 }] } ||
            index != counter || At(7816) is not { OpCode: OpCode.Add, Operands: [var p, var q, Immediate { Value: 4 }] } inc ||
            p != ptr || q != ptr || At(7772)?.Operands is not [MethodAnalysisContext { Name: "TryConvertTo" }, _, _,
                AddressOf { Target: LocalVariable { Type: { FullName: "PlantType" } plantType } plant }] ||
            !code.Any(i => i.Operands is [var dest, Immediate { Value: 0 }] && dest == index)) return;
        box.SetOperand(2, new ArrayAccess(array, index));
        Clear(begin);
        Clear(inc);
        foreach (var copy in code.Where(i => i.Index == -1 && i.OpCode == OpCode.Move &&
            i.Operands is [var dst, MemoryOperand { Base: var b }] && dst == raw && b == ptr)) Clear(copy);
        foreach (int n in new[] { 7791, 7800 })
        {
            if (At(n) is not { OpCode: OpCode.Call, Operands: [MethodAnalysisContext
                { FullName: "System.Enum::ToString" } target, _, AddressOf] } convert) continue;
            var obj = new LocalVariable("boxedPlantType" + n, new Register(null, "TEMP_ENUM_" + n), target.DeclaringType);
            var block = graph.Blocks.Single(b => b.Instructions.Contains(convert));
            block.Instructions.Insert(block.Instructions.IndexOf(convert), new Instruction(-1, OpCode.Box, obj, plantType, plant));
            convert.SetOperand(2, obj);
            convert.FusionVirtual = true;
        }
        RemoveUnusedMerges(m, changes);
        changes.Add("restored travel enum array read, conversion and boxed ToString receivers");
    }

    static void RecoverGraveLoop(MethodAnalysisContext m, List<string> changes)
    {
        // The two paths of inlined List.Add increment EDI and save that same
        // integer to [rsp+48]. The first iteration used [rsp+40] instead.
        var raw = m.RawBytes.ToArray();
        if (raw.Length < 0x1F5 ||
            !raw.AsSpan(0x102, 11).SequenceEqual(Convert.FromHexString("33FF488D542440897C2440")) ||
            !raw.AsSpan(0x1B5, 11).SequenceEqual(raw.AsSpan(0x1EA, 11))) return;
        var code = m.ControlFlowGraph!.Instructions.ToArray();
        Instruction? At(int n) => code.SingleOrDefault(i => i.Index == n);
        if (At(70) is not { OpCode: OpCode.Box, Operands: [_, TypeAnalysisContext { FullName: "System.Int32" } integer,
                LocalVariable addr] } box ||
            At(155) is not { OpCode: OpCode.Add, Operands: [LocalVariable index, var left, Immediate { Value: 1 }] } ||
            At(179) is not { OpCode: OpCode.Add, Operands: [var next, var right, Immediate { Value: 1 }] } ||
            index != left || index != next || index != right ||
            !code.Any(i => i.Operands is [var dst, Immediate { Value: 0 }] && dst == index) ||
            At(122) is not { OpCode: OpCode.Add, Operands: [FieldReference { Field.Name: "_version" } version, _, Immediate { Value: 1 }] } ||
            At(123) is not { OpCode: OpCode.Move, Operands: [var array, FieldReference { Field.Name: "_items" } items] } ||
            At(147) is not { OpCode: OpCode.CheckLess, Operands: [_, FieldReference { Field.Name: "_size" } size, ArrayLength capacity] } ||
            At(148) is not { OpCode: OpCode.ConditionalJump } branch ||
            At(154) is not { OpCode: OpCode.CallVoid, Operands: [MethodAnalysisContext { Name: "AddWithResize" },
                LocalVariable { Type: GenericInstanceTypeAnalysisContext { GenericType.FullName: "System.Collections.Generic.List`1" } list } owner,
                var value] } slow ||
            At(173) is not { OpCode: OpCode.Move, Operands: [ArrayAccess write, var obj] } ||
            obj != value || items.Local != owner || version.Local != owner || size.Local != owner ||
            capacity.Array != array || write.Array != array ||
            list.GenericType.Methods.SingleOrDefault(g => g.Name == "Add" && g.Parameters.Count == 1 && !g.IsStatic) is not { } add) return;
        index.Type = integer;
        box.SetOperand(2, index);
        foreach (var i in code.Where(i => i.Index == -1 && i.OpCode == OpCode.Move && i.Operands[0] == addr)) Clear(i);
        branch.OpCode = OpCode.Jump;
        branch.SetOperands(slow);
        slow.SetOperand(0, new ConcreteGenericMethodAnalysisContext(add, list.GenericArguments, []));
        foreach (var ins in code.Where(i => i.Index is 122 or 123 or 147 or 159 or 160 or 173)) Clear(ins);
        RemoveUnusedMerges(m, changes);
        changes.Add("recovered boxed grave resource index and List<GameObject>.Add");
    }

    static void RecoverBoardGrid(MethodAnalysisContext m, List<string> changes)
    {
        if (m.Rva != 0x479500 || m.FullName != "GridSystem::.ctor") return;
        var bytes = m.RawBytes.ToArray();
        if (bytes.Length < 0x78 || !bytes.AsSpan(0x61, 5).SequenceEqual(Convert.FromHexString("48C7442420")) ||
            !bytes.AsSpan(0x6A, 5).SequenceEqual(Convert.FromHexString("48C7442428"))) return;
        var code = m.ControlFlowGraph!.Instructions.ToArray();
        Instruction? At(int n) => code.SingleOrDefault(i => i.Index == n);
        if (At(34) is not { OpCode: OpCode.Call, Operands: [Immediate { Value: 0x18036EDD0 }, var dst,
                ArrayTypeAnalysisContext { Rank: 2, ElementType.FullName: "BoardGrid" } matrix, AddressOf, ..] } allocate ||
            At(52) is not { OpCode: OpCode.Move, Operands: [LocalVariable grid, FieldReference { Field.Name: "grids" }] } ||
            At(124) is not { OpCode: OpCode.Move, Operands: [var bounds, MemoryOperand { Base: var owner, Addend: 16 }] } bound ||
            At(163) is not { OpCode: OpCode.Multiply, Operands: [var offset, MemoryOperand { Base: var b, Addend: 16 }, LocalVariable row] } mul ||
            At(164) is not { OpCode: OpCode.Add, Operands: [var index, var product, LocalVariable column] } plus ||
            At(166) is not { OpCode: OpCode.Call, Operands: [MethodAnalysisContext { Name: "Add", IsVoid: true } append, _,
                FieldReference { Field.Name: "viewable" } list, MemoryOperand { Base: var array, Index: var pos, Addend: 32, Scale: 8 }] } call ||
            array != grid || owner != grid || b != bounds || product != offset || pos != index) return;
        allocate.OpCode = OpCode.NewArr;
        allocate.SetOperands(dst, matrix, new Immediate(BitConverter.ToInt32(bytes, 0x66)),
            new Immediate(BitConverter.ToInt32(bytes, 0x6F)));
        grid.Type = matrix;
        Clear(bound);
        Clear(mul);
        var cell = new LocalVariable("boardCell", new Register(null, "TMP_CELL"), matrix.ElementType);
        plus.OpCode = OpCode.GetRectangular;
        plus.SetOperands(cell, grid, row, column);
        call.OpCode = OpCode.CallVoid;
        call.SetOperands(append, list, cell);
        changes.Add("recovered rank-two BoardGrid constructor and indexed read");
    }

    // Collapse the two IL2CPP interface-offset searches back to their
    // IEnumerator calls. Keep the original resource lookups, branch on the
    // Unity object, warning text and collection writes in their original CFG.
    static void RecoverBulletEnumeration(MethodAnalysisContext m, List<string> changes)
    {
        if (m.Rva != 0x786900 || m.FullName != "ResourcesManager::LoadBullet") return;
        var graph = m.ControlFlowGraph!;
        var code = graph.Instructions.ToArray();
        Instruction? At(int n) => code.SingleOrDefault(i => i.Index == n);
        if (At(107)?.Operands is not [MethodAnalysisContext { FullName: "System.Array::GetEnumerator" },
                LocalVariable { Type: { FullName: "System.Collections.IEnumerator" } type } iterator, _] ||
            At(176)?.Operands is not [Immediate { Value: 0x1802FFAD0 }, _, var source, var firstInterface, Immediate { Value: 0 }, ..] ||
            At(253)?.Operands is not [Immediate { Value: 0x1802FFAD0 }, _, var other, var secondInterface, Immediate { Value: 1 }, ..] ||
            source != other || type != firstInterface || type != secondInterface ||
            At(181) is not { OpCode: OpCode.IndirectCall, Operands: [_, LocalVariable hasItem, var moveSource, ..] } ||
            At(258) is not { OpCode: OpCode.IndirectCall, Operands: [_, LocalVariable current, var readSource, ..] } ||
            moveSource != source || readSource != source ||
            At(286) is not { Operands: [StringLiteral { Value: "il2cpp_object_unbox" }, LocalVariable ptr, var boxed, ..] } unbox ||
            current != boxed || At(310) is not { OpCode: OpCode.Box, Operands: [_, TypeAnalysisContext
                { FullName: "BulletType", IsEnumType: true } bullet, _] } nameBox ||
            At(372) is not { OpCode: OpCode.Box, Operands: [_, TypeAnalysisContext { FullName: "System.Int32" }, _] } idBox ||
            At(428) is not { Operands: [MethodAnalysisContext { Name: "Add" }, _, MemoryOperand { Base: var key }, _] } insert ||
            At(443) is not { Operands: [_, _, var list, MemoryOperand { Base: var item },
                RuntimeMethodInfoAnalysisContext { RepresentedMethod: { Name: "Add", IsVoid: true } add }] } append ||
            ptr != key || ptr != item || At(446) is not { Operands: [Immediate { Value: 0x180426E60 }, ..] } cleanup ||
            type.Methods.SingleOrDefault(x => x.Name == "MoveNext" && x.Parameters.Count == 0) is not { } move ||
            type.Methods.SingleOrDefault(x => x.Name == "get_Current" && x.Parameters.Count == 0) is not { } read ||
            type.DeclaringAssembly.GetTypeByFullName("System.IDisposable")?.Methods.SingleOrDefault(x => x.Name == "Dispose") is not { } dispose ||
            At(123) is not { OpCode: OpCode.CheckEqual } advance || At(126) is not { OpCode: OpCode.ConditionalJump } afterMove ||
            At(201) is not { OpCode: OpCode.CheckEqual } load || At(204) is not { OpCode: OpCode.ConditionalJump } afterRead ||
            At(189) is not { OpCode: OpCode.CheckEqual } test) return;
        hasItem.Type = move.ReturnType;
        current.Type = read.ReturnType;
        ptr.Type = bullet;
        advance.OpCode = load.OpCode = OpCode.Call;
        advance.SetOperands(move, hasItem, iterator);
        load.SetOperands(read, current, iterator);
        afterMove.OpCode = afterRead.OpCode = OpCode.Jump;
        afterMove.SetOperands(test);
        afterRead.SetOperands(unbox);
        unbox.OpCode = OpCode.UnboxValue;
        unbox.SetOperands(ptr, bullet, current);
        nameBox.SetOperand(2, ptr);
        idBox.SetOperand(2, ptr);
        insert.SetOperand(2, ptr);
        append.OpCode = OpCode.CallVoid;
        append.SetOperands(add, list, ptr);
        cleanup.OpCode = OpCode.DisposeEnumerator;
        cleanup.SetOperands(dispose, iterator);
        foreach (var i in code.Where(i => i.Index is (>= 128 and <= 181) or (>= 206 and <= 285)
            or (>= 398 and <= 412) or 480)) Clear(i);
        RemoveUnusedMerges(m, changes);
        changes.Add("recovered IEnumerator.MoveNext, Current, BulletType unbox and conditional Dispose");
    }

    static void RecoverVectorCopies(MethodAnalysisContext m, List<string> changes)
    {
        if (m.Rva != 0x979EC0 || m.FullName != "UI.UIConfig::.ctor") return;
        var code = Code(m);
        for (int n = 0; n + 4 <= code.Length; n++)
        {
            if (code[n..(n+4)] is not [
                { OpCode: OpCode.Move, Operands: [var cls, TypeAnalysisContext { FullName: "UnityEngine.Vector2" } type] },
                { OpCode: OpCode.Move, Operands: [var fields, MemoryOperand { Base: var parent, Addend: 0xB8 }] },
                { OpCode: OpCode.Move, Operands: [FieldReference dest, FieldReference { Field.Name: "zeroVector" } src] },
                { OpCode: OpCode.Move, Operands: [MemoryOperand { Base: var instance, Addend: var address },
                    MemoryOperand { Base: var storage, Addend: 4 }] }
            ] || fields != src.Local || storage != fields || dest.Local != instance || parent != cls ||
                dest.Field.FieldType != type || address != dest.Field.Offset + 4 ||
                type.Methods.SingleOrDefault(g => g.Name == "get_zero" && g.IsStatic && g.Parameters.Count == 0 &&
                    g.ReturnType == type) is not { } getter) continue;
            var vector = new LocalVariable("vector" + n, new Register(null, "TEMP_VECTOR_" + n), type);
            code[n].OpCode = OpCode.Call;
            code[n].SetOperands(getter, vector);
            Clear(code[n + 1]);
            code[n + 2].SetOperand(1, vector);
            Clear(code[n + 3]);
            changes.Add($"recovered Vector2.zero pair for {dest.Field.Name}");
        }
    }

    static void RecoverCameraPosition(MethodAnalysisContext m, List<string> changes)
    {
        if (m.Rva != 0x7A7270 || m.FullName != "CamaraFollowMouse::ResetCamera") return;
        // Load the original Z constant from .rdata. Both other lanes were
        // zeroed before UNPCKLPS and the by-value Vector3 argument spill.
        var bytes = m.RawBytes.ToArray();
        if (bytes.Length < 0xB6 || !bytes.AsSpan(0x84, 4).SequenceEqual(Convert.FromHexString("F30F1015")) ||
            !bytes.AsSpan(0x8C, 11).SequenceEqual(Convert.FromHexString("0F57C94885C0742D0F57C0")) ||
            !bytes.AsSpan(0x97, 14).SequenceEqual(Convert.FromHexString("F30F115424280F14C1488D542420"))) return;
        var address = (ulong)((long)m.UnderlyingPointer + 0x8C + BitConverter.ToInt32(bytes, 0x88));
        var binary = m.AppContext.Binary;
        if (!binary.TryMapVirtualAddressToRaw(address, out var raw) || raw < 0) return;
        var data = binary.GetRawBinaryContent();
        if (raw + 4 > data.Length) return;
        var graph = m.ControlFlowGraph!;
        if (graph.Instructions.SingleOrDefault(i => i.Index == 103) is not { OpCode: OpCode.CallVoid,
            Operands: [MethodAnalysisContext { FullName: "UnityEngine.Transform::set_position",
                Parameters: [{ ParameterType: { FullName: "UnityEngine.Vector3" } vector }] }, _, AddressOf] } call ||
            vector.Methods.SingleOrDefault(c => c.Name == ".ctor" && c.Parameters.Count == 3 &&
                c.Parameters.All(p => p.ParameterType.FullName == "System.Single")) is not { } ctor) return;
        var block = graph.Blocks.Single(b => b.Instructions.Contains(call));
        var value = new LocalVariable("position", new Register(null, "TMP_VECTOR"), vector);
        int before = block.Instructions.IndexOf(call);
        block.Instructions.Insert(before, new Instruction(-1, OpCode.Newobj, value, vector));
        block.Instructions.Insert(before + 1, new Instruction(-1, OpCode.CallVoid, ctor, value,
            new FloatLiteral(0), new FloatLiteral(0), new FloatLiteral(BitConverter.ToSingle(data.Slice((int)raw, 4).ToArray(), 0))));
        call.SetOperand(2, value);
        changes.Add($"recovered Win64 Vector3 argument from original literal at {address:X}");
    }

    public static void RecoverPlantResources(MethodAnalysisContext m, List<string> changes)
    {
        if (m.FullName != "ResourcesManager::LoadPlant") return;
        var graph = m.ControlFlowGraph!;
        var code = graph.Instructions.OrderBy(i => i.Index).ToArray();
        var bytes = m.RawBytes.ToArray();
        if (m.Rva == 0x792A30 && m.Parameters.Count == 4 && bytes.Length >= 0x282 &&
            bytes.AsSpan(0x19, 6).SequenceEqual(Convert.FromHexString("498BF14D8BF0")) &&
            bytes.AsSpan(0x92, 3).SequenceEqual(Convert.FromHexString("488BD6")) &&
            code.SingleOrDefault(i => i.Index == 48) is { OpCode: OpCode.Call,
                Operands: [MethodAnalysisContext { FullName: "System.String::Concat" }, _,
                    LocalVariable path, LocalVariable { Register.Name: "r9" }] } concat &&
            path.Name == m.Parameters[1].ParameterName && m.Parameters[2].ParameterType.FullName == "System.String")
        {
            // RSI contains the original R9 before metadata setup clobbers it.
            // Never feed later Dictionary method handles into String.Concat.
            var suffix = m.Parameters[2];
            concat.SetOperand(3, new LocalVariable(suffix.ParameterName, new Register(null, "r9"), suffix.ParameterType));
            changes.Add("restored prefab suffix from saved R9");
            // On either error path the enum is saved from EDI before boxing.
            // RCX/RDI then hold the exception, which must not become the enum.
            if (bytes.Length > 0x30F && bytes.AsSpan(0x1F, 2).SequenceEqual(Convert.FromHexString("8BFA")) &&
                bytes.AsSpan(0x291, 4).SequenceEqual(Convert.FromHexString("897C2460")) &&
                bytes.AsSpan(0x30B, 4).SequenceEqual(Convert.FromHexString("897C2460")) &&
                m.ParameterLocals.SingleOrDefault(p => p.Name == m.Parameters[0].ParameterName) is { } kind)
            {
                foreach (var box in code.Where(i => i.Index is 313 or 342 && i.OpCode == OpCode.Box &&
                    i.Operands is [_, TypeAnalysisContext type, AddressOf] && type == kind.Type))
                    box.SetOperand(2, kind);
                changes.Add("bound both missing-resource messages to the PlantType argument");
            }
            foreach (var (index, offset, rva) in new[] { (162, 0x178, 0x2F10), (279, 0x251, 0x2F80), (304, 0x27D, 0x2F10) })
            {
                if (bytes[offset] != 0xE8 || 0x792A30 + offset + 5 + BitConverter.ToInt32(bytes, offset + 1) != rva ||
                    code.SingleOrDefault(i => i.Index == index) is not { OpCode: OpCode.Call,
                        Operands: [_, _, var list, LocalVariable element, RuntimeMethodInfoAnalysisContext
                            { RepresentedMethod: { IsVoid: true, Name: "Add", Parameters.Count: 1 } add }] } call) continue;
                var receiver = list is FieldReference field ? field.Field.FieldType : (list as LocalVariable)?.Type;
                if (receiver is not GenericInstanceTypeAnalysisContext
                    { GenericType.FullName: "System.Collections.Generic.List`1", GenericArguments: [var item] } ||
                    receiver.FullName != add.DeclaringType?.FullName || item != element.Type) continue;
                call.OpCode = OpCode.CallVoid;
                call.SetOperands(add, list, element);
                changes.Add($"identified shared append via {add.FullName}");
            }
            RemoveUnusedMerges(m, changes);
        }
        if (m.Rva != 0x792DB0 || bytes.Length < 0x150 ||
            !bytes.AsSpan(0x140, 6).SequenceEqual(Convert.FromHexString("8B7424488BD6"))) return;
        var get = code.SingleOrDefault(i => i.Index == 67);
        var next = code.SingleOrDefault(i => i.Index == 80);
        if (get?.Operands[0] is not MethodAnalysisContext { Name: "GetEnumerator",
                ReturnType: GenericInstanceTypeAnalysisContext { GenericArguments: [var keyType, var valueType] } iterator } ||
            next?.Operands is not [MethodAnalysisContext { Name: "MoveNext" }, _, AddressOf { Target: LocalVariable cursor }] ||
            cursor.Type?.FullName != iterator.FullName || Getter(iterator, "get_Current") is not { } read ||
            read.ReturnType is not GenericInstanceTypeAnalysisContext pair ||
            Getter(pair, "get_Key") is not { } readKey || readKey.ReturnType != keyType) return;
        var lookups = code.Where(i => i.Index is 96 or 101).ToArray();
        if (lookups.Length != 2 || lookups.Any(i => i.Operands is not
            [ConcreteGenericMethodAnalysisContext { Name: "GetValueOrDefault", IsStatic: true } lookup,
             LocalVariable, FieldReference { Field.FieldType: GenericInstanceTypeAnalysisContext dictionary }, LocalVariable] ||
             lookup.BaseMethodContext.GenericParameters.Count != 2 ||
             dictionary.FullName != get.Operands.OfType<FieldReference>().Single().Field.FieldType.FullName) ||
            lookups[0].Operands[3] != lookups[1].Operands[3]) return;
        var key = (LocalVariable)lookups[0].Operands[3];
        key.Type = keyType;
        var entry = new LocalVariable("plantEntry", new Register(null, "TMP_PAIR"), pair);
        get.SetOperand(1, cursor);
        var block = graph.Blocks.Single(b => b.Instructions.Contains(lookups[0]));
        int before = block.Instructions.IndexOf(lookups[0]);
        block.Instructions.Insert(before, new Instruction(-1, OpCode.Call, read, entry, new AddressOf(cursor)));
        block.Instructions.Insert(before + 1, new Instruction(-1, OpCode.Call, readKey, key, new AddressOf(entry)));
        foreach (var lookup in lookups)
        {
            var target = (ConcreteGenericMethodAnalysisContext)lookup.Operands[0];
            lookup.SetOperand(0, new ConcreteGenericMethodAnalysisContext(target.BaseMethodContext, [], [keyType, valueType]));
            ((LocalVariable)lookup.Operands[1]).Type = valueType;
        }
        changes.Add("restored prefab dictionary keys and closed GetValueOrDefault");
        RemoveUnusedMerges(m, changes);
    }

    public static void RecoverMenus(MethodAnalysisContext m, List<string> changes)
    {
        if (m.Rva is not (0x95FF80 or 0x960240 or 0x9606E0 or 0x7CD9C0)) return;
        var graph = m.ControlFlowGraph!;
        var code = graph.Instructions.Where(i => i.Index >= 0).OrderBy(i => i.Index).ToArray();
        foreach (var get in code.Where(i => i.OpCode == OpCode.Call &&
                     i.Operands[0] is MethodAnalysisContext { Name: "GetEnumerator" }))
        {
            if (get.Operands[1] is not LocalVariable { Type: GenericInstanceTypeAnalysisContext
                { GenericArguments: [{ FullName: "BaseMenu" or "UnityEngine.Collider2D" } menu] } iterator } ||
                Getter(iterator, "get_Current") is not { } read || read.ReturnType != menu) continue;
            var seq = code.SkipWhile(i => i.Index <= get.Index).TakeWhile(i => i.OpCode != OpCode.CallVoid ||
                i.Operands[0] is not (MethodAnalysisContext { Name: "Dispose" } or Immediate { Value: 0x1803F79A0 })).ToArray();
            if (seq.Length < 6 || seq[0].Operands is not [MethodAnalysisContext { Name: "MoveNext" }, _,
                    AddressOf { Target: LocalVariable cursor }] ||
                code.FirstOrDefault(i => i.Index > seq[^1].Index) is not
                    { OpCode: OpCode.CallVoid, Operands: [_, AddressOf { Target: var disposed }, ..] } dispose ||
                disposed != cursor) continue;
            LocalVariable item;
            if (menu.FullName == "UnityEngine.Collider2D")
            {
                if (m.Rva != 0x7CD9C0 || seq[3].OpCode != OpCode.Jump ||
                    seq[4].Operands is not [MethodAnalysisContext { FullName: "UnityEngine.Object::op_Inequality" },
                        _, LocalVariable collider, Immediate { Value: 0 }] ||
                    !seq.Any(i => i.Operands is [MethodAnalysisContext { FullName: "UnityEngine.Behaviour::set_enabled" },
                        var target, Immediate { Value: 0 or 1 }] && target == collider)) continue;
                item = collider;
            }
            else if (seq[3] is { OpCode: OpCode.CheckEqual, Operands: [_, LocalVariable receiverItem, Immediate { Value: 0 }] })
                item = receiverItem;
            else continue;
            var move = iterator.GenericType.Methods.SingleOrDefault(x => x.Name == "MoveNext" && !x.IsStatic && x.Parameters.Count == 0);
            var close = iterator.GenericType.Methods.SingleOrDefault(x => x.Name == "Dispose" && !x.IsStatic && x.Parameters.Count == 0);
            if (move == null || close == null) continue;
            cursor.Type = iterator;
            item.Type = menu;
            get.SetOperand(1, cursor);
            seq[0].SetOperand(0, new ConcreteGenericMethodAnalysisContext(move, iterator.GenericArguments, []));
            dispose.SetOperands(new ConcreteGenericMethodAnalysisContext(close, iterator.GenericArguments, []), new AddressOf(cursor));
            var block = graph.Blocks.Single(b => b.Instructions.Contains(seq[3]));
            block.Instructions.Insert(block.Instructions.IndexOf(seq[3]), new Instruction(-1, OpCode.Call, read, item, new AddressOf(cursor)));
            changes.Add($"restored List<{menu.FullName}>.Enumerator Current and shared MoveNext");
            foreach (var call in seq.Where(i => i.OpCode == OpCode.IndirectCall))
            {
                if (call.Operands is not [MemoryOperand { Base: LocalVariable klass, Addend: var offset, Index: null },
                    _, LocalVariable receiver, ..] || receiver != item || offset < 0x138 || (offset - 0x138) % 16 != 0) continue;
                var slot = (offset - 0x138) / 16;
                var method = menu.Methods.SingleOrDefault(x => x.Definition?.slot == slot && x.IsVirtual &&
                    !x.IsStatic && x.IsVoid && (x.Parameters.Count == 0 ||
                    x.Parameters.Count == 1 && x.Parameters[0].ParameterType.FullName == "System.Boolean"));
                var readClass = seq.SingleOrDefault(i => i.OpCode == OpCode.Move &&
                    i.Operands is [var dst, MemoryOperand { Base: var ptr, Addend: 0 }] && dst == klass && ptr == item);
                if (method == null || readClass == null || call.Operands[3 + method.Parameters.Count] is not
                    MemoryOperand { Base: var meta, Addend: var address } || meta != klass || address != offset + 8 ||
                    method.Parameters.Count == 1 && call.Operands[3] is not Immediate { Value: 0 or 1 }) continue;
                Clear(readClass);
                foreach (var load in seq.Where(i => i.OpCode == OpCode.Move &&
                    i.Operands is [_, MemoryOperand { Base: var owner, Addend: var n }] && owner == klass && n == address))
                    Clear(load);
                call.OpCode = OpCode.CallVoid;
                call.FusionVirtual = true;
                if (method.Parameters.Count == 1) call.SetOperands(method, item, call.Operands[3]);
                else call.SetOperands(method, item);
                changes.Add($"BaseMenu slot {slot} -> {method.FullName}");
            }
        }
        if (m.Rva == 0x960240)
        {
            // Both calls at these sites enter the same shared List<T>.Add
            // implementation at 0x180002F10. R8 still holds its exact MethodInfo.
            var bytes = m.RawBytes.ToArray();
            foreach (var (index, rva) in new[] { (224, 0x960477), (265, 0x9604B4) })
            {
                int pos = rva - (int)m.Rva;
                if (bytes.Length < pos + 5 || bytes[pos] != 0xE8 ||
                    rva + 5 + BitConverter.ToInt32(bytes, pos + 1) != 0x2F10 ||
                    code.SingleOrDefault(i => i.Index == index) is not { OpCode: OpCode.Call, Operands: [_, _,
                        LocalVariable list, LocalVariable menuItem, RuntimeMethodInfoAnalysisContext
                        { RepresentedMethod: { Name: "Add", IsVoid: true } add }] } invoke ||
                    list.Type?.FullName != add.DeclaringType?.FullName || menuItem.Type?.FullName != "BaseMenu") continue;
                invoke.OpCode = OpCode.CallVoid;
                invoke.SetOperands(add, list, menuItem);
                changes.Add("resolved native List<BaseMenu>.Add via MethodInfo");
            }
            var append = code.Where(i => i.Index is >= 358 and <= 406 && i.Index != 360).ToArray();
            var sizeLoad = code.SingleOrDefault(i => i.Index == 360);
            if (append is [
                { OpCode: OpCode.Add, Operands: [FieldReference { Field.Name: "_version" } version, _, Immediate { Value: 1 }] },
                { OpCode: OpCode.Move, Operands: [var array, FieldReference { Field.Name: "_items" } items] },
                { OpCode: OpCode.CheckEqual }, { OpCode: OpCode.ConditionalJump },
                { OpCode: OpCode.CheckLess }, { OpCode: OpCode.ConditionalJump },
                { OpCode: OpCode.CallVoid, Operands: [MethodAnalysisContext { Name: "AddWithResize" },
                    LocalVariable { Type: GenericInstanceTypeAnalysisContext { GenericType.FullName: "System.Collections.Generic.List`1",
                        GenericArguments: [{ FullName: "BaseMenu" }] } type } target, var element] } slow,
                { OpCode: OpCode.Jump }, { OpCode: OpCode.Add }, { OpCode: OpCode.Move },
                { OpCode: OpCode.Move, Operands: [ArrayAccess access, var value] }
            ] && value == element && version.Local == target && items.Local == target && access.Array == array &&
                (sizeLoad == null || sizeLoad is { OpCode: OpCode.Move, Operands: [var counter, FieldReference { Field.Name: "_size" } size] }
                    && size.Local == target && access.Index == counter) &&
                type.GenericType.Methods.SingleOrDefault(g => g.Name == "Add" && !g.IsStatic && g.Parameters.Count == 1) is { } original)
            {
                slow.SetOperand(0, new ConcreteGenericMethodAnalysisContext(original, type.GenericArguments, []));
                append[3].OpCode = OpCode.Jump;
                append[3].SetOperands(slow);
                foreach (int i in new[] { 0, 1, 2, 4, 5, 8, 9, 10 }) Clear(append[i]);
                if (sizeLoad != null) Clear(sizeLoad);
                if (code.SingleOrDefault(i => i.Index == 175) is
                    { OpCode: OpCode.Add, Operands: [var tmp, var obj, Immediate { Value: 48 }] } barrier &&
                    sizeLoad != null && tmp == access.Index && obj == value &&
                    code.Any(i => i.Index == 174 && i.Operands[0] is FieldReference
                        { Field.Name: "canvasGroup", Field.Offset: 48 } field && field.Local == obj))
                    Clear(barrier);
                changes.Add("restored inlined List<BaseMenu>.Add");
            }
        }
        RemoveUnusedMerges(m, changes);
    }

    // Recover the two specializations of foreach (var pair in dictionary)
    // with inlined List<T>.Add(pair.Key). Validate both paths of the append,
    // including the key register, backing-array stride and loop back edges.
    public static void RecoverResourceKeys(MethodAnalysisContext m, List<string> changes)
    {
        if (m.Rva != 0x793B40 || m.FullName != "ResourcesManager::.ctor") return;
        var bytes = m.RawBytes.ToArray();
        if (bytes.Length < 0xB80 ||
            !bytes.AsSpan(0x79454F - 0x793B40, 4).SequenceEqual(Convert.FromHexString("8B542440")) ||
            !bytes.AsSpan(0x79465C - 0x793B40, 4).SequenceEqual(Convert.FromHexString("8B542468"))) return;
        var graph = m.ControlFlowGraph!;
        var code = graph.Instructions.Where(i => i.Index >= 0).OrderBy(i => i.Index).ToArray();
        foreach (var start in new[] { 511, 632 })
        {
            var seq = code.SkipWhile(i => i.Index < start).Take(24).ToArray();
            if (seq is not [
                { OpCode: OpCode.Call, Operands: [MethodAnalysisContext { Name: "GetEnumerator",
                    ReturnType: GenericInstanceTypeAnalysisContext { GenericArguments: [var keyType, _] } iterator },
                    LocalVariable, _] } get,
                { OpCode: OpCode.Call, Operands: [MethodAnalysisContext { Name: "MoveNext" }, _, AddressOf { Target: LocalVariable current }] } step,
                { OpCode: OpCode.Not }, { OpCode: OpCode.ConditionalJump },
                { OpCode: OpCode.Move, Operands: [_, FieldReference { Field.FieldType: GenericInstanceTypeAnalysisContext
                    { GenericType.FullName: "System.Collections.Generic.List`1", GenericArguments: [var element] } list } dest] } load,
                { OpCode: OpCode.CheckEqual }, { OpCode: OpCode.ConditionalJump },
                { OpCode: OpCode.Add, Operands: [MemoryOperand { Addend: 0x1C }, _, Immediate { Value: 1 }] },
                { OpCode: OpCode.Move, Operands: [var array, MemoryOperand { Addend: 0x10 }] },
                { OpCode: OpCode.Move, Operands: [var size, MemoryOperand { Addend: 0x18 }] },
                { OpCode: OpCode.CheckEqual }, { OpCode: OpCode.ConditionalJump },
                { OpCode: OpCode.CheckLess }, { OpCode: OpCode.ConditionalJump },
                { OpCode: OpCode.CallVoid, Operands: [MethodAnalysisContext { Name: "AddWithResize" }, FieldReference slow, var keyArg] },
                { OpCode: OpCode.Jump },
                { OpCode: OpCode.Add }, { OpCode: OpCode.Move },
                { OpCode: OpCode.CheckGreaterOrEqual }, { OpCode: OpCode.ConditionalJump },
                { OpCode: OpCode.Move, Operands: [MemoryOperand { Base: var backing, Index: var index, Addend: 32, Scale: 4 }, var item] },
                { OpCode: OpCode.Jump },
                { OpCode: OpCode.CallVoid, Operands: [MethodAnalysisContext { Name: "Dispose" }, AddressOf { Target: var disposed }] },
                { OpCode: OpCode.Jump }
            ] || current.Type?.FullName != iterator.FullName || disposed != current || keyType != element ||
                !element.IsEnumType || keyArg != item || backing != array || index != size ||
                slow.Field != dest.Field || !slow.Local.IsThis || !dest.Local.IsThis) continue;
            var addMethod = list.GenericType.Methods.SingleOrDefault(f => f.Name == "Add" && f.Parameters.Count == 1 &&
                f.IsVoid && !f.IsStatic);
            if (addMethod == null || Getter(iterator, "get_Current") is not { } read ||
                read.ReturnType is not GenericInstanceTypeAnalysisContext pair ||
                Getter(pair, "get_Key") is not { } readKey || readKey.ReturnType != keyType) continue;
            var add = new ConcreteGenericMethodAnalysisContext(addMethod, list.GenericArguments, []);
            var entry = new LocalVariable("currentPair", new Register(null, "TEMP_PAIR"), pair);
            var key = new LocalVariable("currentKey", new Register(null, "TEMP_KEY"), keyType);
            var block = graph.Blocks.Single(b => b.Instructions.Contains(load));
            get.SetOperand(1, current);
            load.OpCode = OpCode.Call;
            load.SetOperands(read, entry, new AddressOf(current));
            block.Instructions.Insert(block.Instructions.IndexOf(load) + 1,
                new Instruction(-1, OpCode.Call, readKey, key, new AddressOf(entry)));
            seq[5].OpCode = OpCode.CallVoid;
            seq[5].FusionVirtual = true;
            seq[5].SetOperands(add, dest, key);
            seq[6].OpCode = OpCode.Jump;
            seq[6].SetOperands(step);
            foreach (var ins in seq[7..22]) Clear(ins);
            changes.Add($"matched foreach key append {dest.Field.Name}");
        }
        // The sole use of this address is the native GC write barrier that
        // immediately follows the managed reference store already emitted.
        if (code.SingleOrDefault(i => i.Index == 494) is { OpCode: OpCode.Add, Operands:
            [_, LocalVariable { IsThis: true }, Immediate { Value: 184 }] } address &&
            bytes.AsSpan(0x7944C7 - 0x793B40, 15).SequenceEqual(Convert.FromHexString("488D8FB8000000488BD0E80AA9BDFF")))
            Clear(address);
        RemoveUnusedMerges(m, changes);
    }

    // A KeyValuePair<enum, reference> is copied from enumerator.Current in XMM1.
    // The low dword is the key and the high qword becomes the object argument.
    // Only split the pair when both native extracts and the typed Add agree.
    public static void RecoverDictionaryPair(MethodAnalysisContext m, List<string> changes)
    {
        if (m.Rva is not (0x774D10 or 0x77AC50)) return;
        var bytes = m.RawBytes.ToArray();
        bool plant = m.Rva == 0x774D10;
        bool Match(int rva, string hex)
        {
            var pattern = Convert.FromHexString(hex);
            int offset = rva - (int)m.Rva;
            return offset >= 0 && offset <= bytes.Length - pattern.Length &&
                bytes.AsSpan(offset, pattern.Length).SequenceEqual(pattern);
        }
        if (!Match(plant ? 0x77504D : 0x77AF8F, "0F104424700F11442430") ||
            !Match(plant ? 0x7750A9 : 0x77AFE5, "0F104C24400F114C2460") ||
            !(plant ? Match(0x7750F1, "660F6FC1660F73D80866480F7EC64C8BC666410F7ECF418BD7") :
                Match(0x77B02D, "660F6FC1660F73D80866490F7EC0660F7ECA"))) return;
        var graph = m.ControlFlowGraph!;
        var seq = graph.Instructions.OrderBy(i => i.Index).ToArray();
        var get = seq.SingleOrDefault(i => i.OpCode == OpCode.Call &&
            i.Operands[0] is MethodAnalysisContext { Name: "GetEnumerator" });
        var step = seq.SingleOrDefault(i => i.OpCode == OpCode.Call &&
            i.Operands[0] is MethodAnalysisContext { Name: "MoveNext" });
        if (get?.Operands[1] is not LocalVariable { Type: GenericInstanceTypeAnalysisContext
                { GenericArguments: [var keyType, var valueType] } iterator } ||
            step?.Operands[2] is not AddressOf { Target: LocalVariable current } ||
            current.Type?.FullName != iterator.FullName || !keyType.IsEnumType || valueType.IsValueType) return;
        var shift = seq.SingleOrDefault(i => i.OpCode == OpCode.NotImplemented &&
            i.Operands[0].ToString()!.Contains("psrldq xmm0,8", StringComparison.OrdinalIgnoreCase));
        if (shift == null) return;
        var block = graph.Blocks.Single(b => b.Instructions.Contains(shift));
        int index = block.Instructions.IndexOf(shift);
        if (block.Instructions.ElementAtOrDefault(index + 1) is not
            { OpCode: OpCode.CallVoid, Operands: [ConcreteGenericMethodAnalysisContext
                { Name: "Add", TypeGenericParameters: [var k, var v] }, _, LocalVariable packed, var duplicate] } ||
            packed != duplicate || k != keyType || v != valueType) return;
        var read = Getter(iterator, "get_Current");
        if (read?.ReturnType is not GenericInstanceTypeAnalysisContext pair ||
            pair.GenericType.FullName != "System.Collections.Generic.KeyValuePair`2" ||
            Getter(pair, "get_Key") is not { } readKey || Getter(pair, "get_Value") is not { } readValue ||
            readKey.ReturnType != keyType || readValue.ReturnType != valueType) return;
        var entry = new LocalVariable("currentPair", new Register(null, "TEMP_PAIR"), pair);
        var key = new LocalVariable("currentKey", new Register(null, "TEMP_KEY"), keyType);
        get.SetOperand(1, current);
        packed.Type = valueType;
        shift.OpCode = OpCode.Call;
        shift.SetOperands(read, entry, new AddressOf(current));
        block.Instructions.Insert(index + 1, new Instruction(-1, OpCode.Call, readKey, key, new AddressOf(entry)));
        block.Instructions.Insert(index + 2, new Instruction(-1, OpCode.Call, readValue, packed, new AddressOf(entry)));
        foreach (var call in seq)
            if (call.OpCode == OpCode.CallVoid && call.Operands is [ConcreteGenericMethodAnalysisContext
                { Name: "Add", TypeGenericParameters: [var arg, _] }, _, var input, _] &&
                arg == keyType && input == packed) call.SetOperand(2, key);
        changes.Add($"restored {pair.FullName} from two XMM lanes");
    }

    // This IL2CPP build inlined List<T>.Add after TryGetValue. The success path
    // and the new-list path both write [rsp+40h]. SSA discarded the former
    // after the byref store. Check those addresses as well as both append paths.
    public static void RecoverListAppend(MethodAnalysisContext m, List<string> changes)
    {
        if (m.Rva != 0x747700 || m.FullName != "Zombie::Start") return;
        var bytes = m.RawBytes.ToArray();
        if (bytes.Length < 0x500 ||
            !bytes.AsSpan(0x497, 5).SequenceEqual(Convert.FromHexString("4C8D442440")) ||
            !bytes.AsSpan(0x4CA, 5).SequenceEqual(Convert.FromHexString("48895C2440")) ||
            !bytes.AsSpan(0x4FA, 5).SequenceEqual(Convert.FromHexString("488B4C2440"))) return;
        var code = m.ControlFlowGraph!.Instructions.Where(i => i.Index >= 496 && i.Index < 620)
            .OrderBy(i => i.Index).ToArray();
        if (code is not [
                { OpCode: OpCode.Call, Operands: [MethodAnalysisContext { Name: "TryGetValue" }, var found, _, _,
                    AddressOf { Target: LocalVariable previous }] } lookup,
                { OpCode: OpCode.ConditionalJump, Operands: [_, var success] },
                { OpCode: OpCode.Newobj, Operands: [LocalVariable list, GenericInstanceTypeAnalysisContext
                    { GenericType.FullName: "System.Collections.Generic.List`1", GenericArguments: [var element] } type] },
                { OpCode: OpCode.CallVoid, Operands: [MethodAnalysisContext { Name: ".ctor" }, var instance] },
                { OpCode: OpCode.Move },
                { OpCode: OpCode.CallVoid, Operands: [MethodAnalysisContext { Name: "set_Item" }, _, _, var assigned] },
                { OpCode: OpCode.Add, Operands: [FieldReference version, FieldReference oldVersion, Immediate { Value: 1 }] } append,
                { OpCode: OpCode.Move, Operands: [LocalVariable items, FieldReference backing] },
                { OpCode: OpCode.Move, Operands: [LocalVariable index, FieldReference size] },
                { OpCode: OpCode.CheckLess, Operands: [var test, FieldReference count, ArrayLength length] },
                { OpCode: OpCode.ConditionalJump, Operands: [_, var flag] } branch,
                { OpCode: OpCode.CallVoid, Operands: [MethodAnalysisContext { Name: "AddWithResize" }, var slow, LocalVariable value] },
                { OpCode: OpCode.Jump, Operands: [var join] },
                { OpCode: OpCode.Add, Operands: [var incremented, FieldReference oldSize, Immediate { Value: 1 }] },
                { OpCode: OpCode.Move, Operands: [FieldReference newSize, var increment] },
                { OpCode: OpCode.Move, Operands: [ArrayAccess target, var item] }
            ]) return;
        if (found != success || instance != list || assigned != list || slow != list || item != value ||
            test != flag || target.Array != items || target.Index != index || length.Array != items ||
            increment != incremented || value.Type != element || !value.IsThis ||
            previous.Type?.FullName != type.FullName || list.Type?.FullName != type.FullName ||
            version.Field.Name != "_version" || oldVersion.Field.Name != "_version" || backing.Field.Name != "_items" ||
            new[] { count, size, oldSize, newSize }.Any(f => f.Field.Name != "_size" || f.Local != list) ||
            version.Local != list || oldVersion.Local != list || backing.Local != list) return;
        var add = type.GenericType.Methods.SingleOrDefault(method =>
            method.Name == "Add" && !method.IsStatic && method.IsVoid && method.Parameters.Count == 1);
        if (add == null) return;
        lookup.SetOperand(4, new AddressOf(list));
        append.OpCode = OpCode.CallVoid;
        append.SetOperands(new ConcreteGenericMethodAnalysisContext(add, type.GenericArguments, []), list, value);
        branch.OpCode = OpCode.Jump;
        branch.SetOperands(join);
        foreach (var i in new[] { 7, 8, 9, 11, 13, 14, 15 }) Clear(code[i]);
        changes.Add("restored shared out slot and inlined List<T>.Add");
    }

    // GetDict's shared native body walks a four-byte enum array. Cpp2IL
    // aliases the type-test and invalid-cast helpers to Dictionary.Add when
    // resolving RGCTX targets. Check both actual call destinations first.
    static void RecoverResourceDictionary(MethodAnalysisContext m, List<string> changes)
    {
        if (m.ReturnType is not GenericInstanceTypeAnalysisContext {
                GenericType.FullName: "System.Collections.Generic.Dictionary`2", GenericArguments: [var key, var value] } ||
            m.GenericParameters.Count != 2 || !m.IsStatic) return;
        var core = m.AppContext.GetAssemblyByName("mscorlib");
        if (core?.GetTypeByFullName("System.Int32") is not { } integer ||
            core.GetTypeByFullName("System.InvalidCastException") is not { } invalidCast) return;
        var raw = m.RawBytes.ToArray();
        bool DirectCall(int address, int target)
        {
            var i = address - (int)m.Rva;
            return i >= 0 && i + 5 <= raw.Length && raw[i] == 0xE8 &&
                address + 5 + BitConverter.ToInt32(raw, i+1) == target;
        }
        if (!DirectCall(0xD01DA1, 0x36EE00) || !DirectCall(0xD01FC1, 0x36EE20)) return;
        var code = m.ControlFlowGraph!.Instructions.ToArray();
        Instruction? At(int id) => code.SingleOrDefault(i => i.Index == id);
        if (At(22) is not { OpCode: OpCode.CheckNotEqual, Operands: [var cond,
                MemoryOperand { Addend: 0x38, Base: LocalVariable { Type.FullName: "Il2CppMethodInfo" } },
                Immediate { Value: 0 }] } guard ||
            At(23) is not { OpCode: OpCode.ConditionalJump, Operands: [var join, var test] } branch || cond != test ||
            At(107)?.Operands is not [MethodAnalysisContext { FullName: "System.Enum::GetValues" }, var values, _] ||
            At(141) is not { OpCode: OpCode.Call, Operands: [_, LocalVariable array, var src,
                RuntimeClassTypeAnalysisContext { RepresentedType: SzArrayTypeAnalysisContext arrayType }, ..] } check ||
            src != values || arrayType.ElementType.FullName != key.FullName ||
            At(150) is not { OpCode: OpCode.CheckEqual, Operands: [_, var tested, Immediate { Value: 0 }] } || tested != array ||
            At(403) is not { OpCode: OpCode.Call } fail || At(404) is not { OpCode: OpCode.Return } tail ||
            At(155) is not { OpCode: OpCode.Add, Operands: [var ptr, var arr, Immediate { Value: 32 }] } begin || arr != array ||
            At(168)?.Operands is not [_, LocalVariable index, MemoryOperand { Base: var len, Addend: 0x18 }] || len != array ||
            At(180)?.Operands is not [_, var j, MemoryOperand { Base: var len2, Addend: 0x18 }] || j != index || len2 != array ||
            At(234)?.Operands is not [MethodAnalysisContext { Name: "Load", DeclaringType.FullName: "UnityEngine.Resources" },
                LocalVariable resource, _] ||
            At(253) is not { OpCode: OpCode.Call, Operands: [MethodAnalysisContext
                { FullName: "UnityEngine.Object::op_Equality" } eq, _, var operand, Immediate { Value: 0 }] } equality ||
            operand != resource ||
            At(378) is not { OpCode: OpCode.CallVoid, Operands: [MethodAnalysisContext { Name: "Add" }, _,
                MemoryOperand { Base: var pos, Addend: 0 }, var stored] } add || pos != ptr || stored != resource) return;
        foreach (int id in new[]{ 89, 201, 335 })
            if (At(id)?.Operands is not [MethodAnalysisContext { FullName: "System.Type::GetTypeFromHandle" },
                _, RuntimeClassTypeAnalysisContext info] || info.RepresentedType.FullName != key.FullName) return;
        foreach (int id in new[]{ 207, 270, 315 })
            if (At(id) is not { OpCode: OpCode.Box, Operands: [_, RuntimeClassTypeAnalysisContext boxType, AddressOf] } ||
                boxType.RepresentedType.FullName != key.FullName) return;
        foreach (int id in new[]{ 359, 379 })
            if (At(id) is not { OpCode: OpCode.Add, Operands: [var dest, var counter, Immediate { Value: 1 }] } ||
                counter != index || dest != index ||
                At(id+1) is not { OpCode: OpCode.Add, Operands: [var p, var q, Immediate { Value: 4 }] } ||
                p != ptr || q != ptr) return;
        var merges = code.Where(i => i.Index == -1 && i.OpCode == OpCode.Move).ToArray();
        if (merges.Count(i => i.Operands is [var dest, Immediate { Value: 0 }] && dest == index) != 1) return;

        Clear(guard);
        branch.OpCode = OpCode.Jump;
        branch.SetOperands(join);
        array.Type = arrayType;
        check.OpCode = OpCode.CheckReference;
        check.SetOperands(array, arrayType, values);
        fail.OpCode = OpCode.Throw;
        fail.SetOperands(invalidCast);
        Clear(tail);
        index.Type = integer;
        resource.Type = value;
        // A constrained generic value needs box !!1 before the Unity
        // equality operator. Dictionary.Add still consumes !!1 directly.
        var boxed = new LocalVariable("resourceObject", new Register(null, "TEMP_RESOURCE"), eq.DeclaringType);
        var block = m.ControlFlowGraph.Blocks.Single(b => b.Instructions.Contains(equality));
        block.Instructions.Insert(block.Instructions.IndexOf(equality), new Instruction(-1, OpCode.Box, boxed, value, resource));
        equality.SetOperand(2, boxed);
        Clear(begin);
        foreach (int id in new[]{ 360, 380 }) Clear(At(id)!);
        foreach (int id in new[]{ 168, 180 }) At(id)!.SetOperand(2, new ArrayLength(array));
        foreach (int id in new[]{ 89, 201, 335 }) At(id)!.SetOperand(2, key);
        foreach (int id in new[]{ 207, 270, 315 })
        {
            var box = At(id)!;
            box.SetOperand(1, key);
            box.SetOperand(2, new ArrayAccess(array, index));
        }
        add.SetOperand(2, new ArrayAccess(array, index));
        // Only the zero initialization of the loop index survives. Its
        // register also held the array going into the now explicit throw.
        foreach (var copy in merges.Where(i => i.Operands is [var dst, var from] && dst == index && from == values))
            Clear(copy);
        RemoveUnusedMerges(m, changes);
        // Discard the copies whose sole readers were the eliminated merges.
        RemoveUnusedMerges(m, changes);
        // The CLR resolves even unused local signatures on entry. IL2CPP's
        // shared System.Int32Enum stands for TKey in both stack spills.
        foreach (var local in m.Locals.Where(l => l.Type?.FullName == "System.Int32Enum"))
            local.Type = key;
        changes.Add("restored generic enum array iteration and resource dictionary value type");
    }

    // The IL2CPP generic context contains the handle for T, followed by
    // the class of T[]. The managed method uses a generic token and a checked
    // array cast. Keep the original null, type-test and exception paths.
    static void RecoverEnumValues(MethodAnalysisContext m, List<string> changes)
    {
        if (m.Rva != 0xD01FD0 || m.FullName != "Core.Lawnf::GetEnumValues" ||
            !m.IsStatic || m.Parameters.Count != 0 || m.GenericParameters.Count != 1 ||
            m.ReturnType is not SzArrayTypeAnalysisContext array) return;
        var ops = Code(m).Where(i => i.Index >= 0).ToArray();
        if (ops is not [
            { Index: 16, OpCode: OpCode.CheckNotEqual, Operands: [var cond,
                MemoryOperand { Addend: 0x38, Index: null, Base: LocalVariable { Type.FullName: "Il2CppMethodInfo" } },
                Immediate { Value: 0 }] } guard,
            { Index: 17, OpCode: OpCode.ConditionalJump, Operands: [var join, var test] } branch,
            { OpCode: OpCode.Call, Operands: [MethodAnalysisContext { FullName: "System.Type::GetTypeFromHandle" },
                var type, RuntimeClassTypeAnalysisContext { RepresentedType: var parameter }] } getType,
            { OpCode: OpCode.Call, Operands: [MethodAnalysisContext { FullName: "System.Enum::GetValues" },
                var values, var typeArg] },
            { OpCode: OpCode.CheckNotEqual, Operands: [_, var tested, Immediate { Value: 0 }] },
            { OpCode: OpCode.ConditionalJump },
            { OpCode: OpCode.Call, Operands: [Immediate { UnsignedValue: 0x18036EE00 }, var result, var input,
                RuntimeClassTypeAnalysisContext { RepresentedType: var target }, ..] } check,
            { OpCode: OpCode.CheckNotEqual, Operands: [_, var checkedValue, Immediate { Value: 0 }] },
            { OpCode: OpCode.ConditionalJump },
            { OpCode: OpCode.Call, Operands: [Immediate { UnsignedValue: 0x18036EE20 }, var failure, var badInput,
                RuntimeClassTypeAnalysisContext { RepresentedType: var expected }, ..] } fail
        ] || cond != test || typeArg != type || values != input || values != tested || result != checkedValue ||
            badInput != input || parameter.FullName != array.ElementType.FullName ||
            target.FullName != array.FullName || expected.FullName != array.FullName) return;
        Clear(guard);
        branch.OpCode = OpCode.Jump;
        branch.SetOperands(join);
        getType.SetOperand(2, array.ElementType);
        check.OpCode = OpCode.CheckReference;
        check.SetOperands(result, array, input);
        fail.OpCode = OpCode.CastReference;
        fail.SetOperands(failure, array, badInput);
        changes.Add("recovered generic enum token and checked array cast");
    }

    public static void Recover(MethodAnalysisContext m, List<string> changes)
    {
        RecoverEnumValues(m, changes);
        // IL2CPP folds empty derived constructors into a single native tail
        // thunk. In managed code, each caller must initialize its direct base.
        if (m.Name == ".ctor" && !m.IsStatic && m.Parameters.Count == 0 && m.UnderlyingPointer != 0 &&
            m.DeclaringType is { IsValueType: false, BaseType: { } parent } && parent != m.DeclaringType &&
            Code(m) is [{ OpCode: OpCode.CallVoid, Operands: [MethodAnalysisContext
                { Name: ".ctor", Parameters.Count: 0 } original, LocalVariable { IsThis: true }] } forward] &&
            original.DeclaringType != parent && parent.Methods.SingleOrDefault(candidate =>
                candidate.Name == ".ctor" && !candidate.IsStatic && candidate.Parameters.Count == 0 &&
                candidate.DeclaringType == parent && candidate.UnderlyingPointer == m.UnderlyingPointer) is { } direct)
        {
            forward.SetOperand(0, direct);
            changes.Add($"restored folded base constructor {direct.FullName}");
        }
        RecoverCameraPosition(m, changes);
        RecoverBoardGrid(m, changes);
        RecoverBulletEnumeration(m, changes);
        RecoverVectorCopies(m, changes);
        if (m.Rva == 0x7AF970 && m.FullName == "SoundManager::.ctor")
        {
            var init = Code(m).Where(i => i.Index is >= 238 and <= 280).ToArray();
            if (init is [
                { OpCode: OpCode.Newobj, Operands: [var instance, TypeAnalysisContext { FullName: "MusicUpdater" }] },
                { OpCode: OpCode.CallVoid, Operands: [MethodAnalysisContext { Rva: 0x7AAAC0, Name: ".ctor" } ctor, var obj, ..] },
                { OpCode: OpCode.Move, Operands: [FieldReference { Field.Name: "music" }, LocalVariable first] },
                { OpCode: OpCode.Move, Operands: [FieldReference { Field.Name: "musicDrum" }, LocalVariable second] },
                { OpCode: OpCode.Call, Operands: [MethodAnalysisContext { FullName: "UnityEngine.AudioSource::get_volume" }, var v1, var music] },
                { OpCode: OpCode.Move, Operands: [FieldReference { Field.Name: "musicVolume" }, var vol1] },
                { OpCode: OpCode.Call, Operands: [MethodAnalysisContext { FullName: "UnityEngine.AudioSource::get_volume" }, var v2, var drum] },
                { OpCode: OpCode.Move, Operands: [FieldReference { Field.Name: "drumVolume" }, var vol2] }
            ] && first == music && second == drum && v1 == vol1 && v2 == vol2 && obj == instance &&
                init.Skip(2).Where(i => i.OpCode == OpCode.Move).All(i => ((FieldReference)i.Operands[0]).Local == instance) &&
                ctor.Parameters.Count == 2 && first.Type == ctor.Parameters[0].ParameterType && second.Type == ctor.Parameters[1].ParameterType)
            {
                init[1].SetOperands(ctor, instance, first, second);
                foreach (var i in init.Skip(2)) Clear(i);
                changes.Add("restored MusicUpdater constructor and both AudioSource arguments");
            }
        }
        if (m.FullName == "UIMgr::EnterMainMenu" && loop != null &&
            loopShape is ["read menuStack","check _size 0","ConditionalJump","call UIResourcesLoader::Pop","read menuStack"])
        {
            var body = Code(m);
            for (int start = 0; start + loopShape.Length <= body.Length; start++)
            {
                var seq = body[start..(start+loopShape.Length)];
                if (!seq.Select(Key).SequenceEqual(loopShape) ||
                    seq[0].Operands[1] is not FieldReference first ||
                    seq[4].Operands[1] is not FieldReference last ||
                    seq[1].Operands[1] is not FieldReference size ||
                    !ReferenceEquals(first.Local, last.Local) || !ReferenceEquals(seq[3].Operands[1], first.Local) ||
                    !ReferenceEquals(seq[0].Operands[0], size.Local) || !ReferenceEquals(seq[4].Operands[0], size.Local) ||
                    !ReferenceEquals(seq[1].Operands[0], seq[2].Operands[1]) ||
                    first.Local.Type != loop.DeclaringType) continue;
                var exit = seq[2].Operands[0];
                seq[0].OpCode = OpCode.CallVoid;
                seq[0].SetOperands(loop, first.Local);
                Clear(seq[1]);
                seq[2].OpCode = OpCode.Jump;
                seq[2].SetOperands(exit);
                Clear(seq[3]);
                Clear(seq[4]);
                changes.Add($"restored inline loop {loop.FullName}");
                break;
            }
        }
        if (m.FullName == "GameAPP::LoadResources" && initializer != null && initShape.Length == 8)
        {
            var code = Code(m);
            if (code.Length < 9 || code[0].OpCode != OpCode.Newobj ||
                code[0].Operands[0] is not LocalVariable obj || obj.Type != initializer.DeclaringType ||
                !code[1..7].Select(Key).SequenceEqual(initShape.Take(6)) ||
                code[7].OpCode != OpCode.CallVoid || code[7].Operands[0] != initializer ||
                !ReferenceEquals(code[7].Operands[1],obj) || code[7].Operands[2] is not Immediate { Value: 0 } ||
                Key(code[8]) != initShape[7] || code[8].Operands is not [MethodAnalysisContext load,
                    LocalVariable instance, StringLiteral path] || instance != obj ||
                load.DeclaringType != initializer.DeclaringType || load.Parameters.Count != 1 ||
                load.Parameters[0].ParameterType.FullName != "System.String") return;
            foreach (var index in new[]{1,4})
            {
                if (code[index].OpCode != OpCode.Newobj ||
                    code[index+1].Operands is not [MethodAnalysisContext { Name: ".ctor" }, LocalVariable temp] ||
                    !ReferenceEquals(temp,code[index].Operands[0]) ||
                    code[index+2].Operands is not [FieldReference field, LocalVariable value] ||
                    field.Local != obj || temp != value) return;
            }
            for (int i=1; i<7; ++i) Clear(code[i]);
            code[7].SetOperands(initializer,obj,path);
            Clear(code[8]);
            changes.Add($"restored inline initializer {initializer.FullName}");
        }
    }
}
