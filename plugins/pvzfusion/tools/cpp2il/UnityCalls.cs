using Cpp2IL.Core.ISIL;
using Cpp2IL.Core.Model.Contexts;
using System.Reflection;

static class UnityCalls
{
    // The only supported input is the pinned Windows build. This RVA is its
    // IL2CPP no-argument interface invoker (slot, interface, instance).
    const ulong InvokeInterface0 = 0x1800034F0;

    static TypeAnalysisContext? OperandType(IOperand operand) => operand switch
    {
        LocalVariable local => local.Type,
        FieldReference field => field.Field.FieldType,
        ArrayAccess { Array.Type: SzArrayTypeAnalysisContext array } => array.ElementType,
        _ => null
    };

    static bool InstanceStorage(FieldAnalysisContext f) => !f.IsStatic && f.Offset >= 0 &&
        (f.Attributes & FieldAttributes.Literal) == 0;

    // SSA destruction may choose a concrete sibling as the type of a merge
    // local. Use the nearest common managed base of all incoming references.
    static void MergeTypes(MethodAnalysisContext context, List<string> changes)
    {
        var instructions = context.ControlFlowGraph!.Instructions;
        foreach (var group in instructions.Where(i => i.Destination is LocalVariable)
                     .GroupBy(i => (LocalVariable)i.Destination!))
        {
            if (group.Key is not { IsThis: false, Type: { IsValueType: false } original } ||
                group.Count() < 2 || group.Any(i => i.Index != -1 || i.OpCode != OpCode.Move)) continue;
            var types = group.Select(i => OperandType(i.Operands[1])).Distinct().ToArray();
            if (types.Length < 2 || !types.Contains(original) ||
                types.Any(t => t is not { IsValueType: false } || t.DeclaringAssembly.Name != "Assembly-CSharp")) continue;
            static bool DerivesFrom(TypeAnalysisContext? t, TypeAnalysisContext parent)
            {
                for (; t != null; t = t.BaseType) if (t == parent) return true;
                return false;
            }
            for (var parent = original; parent?.DeclaringAssembly.Name == "Assembly-CSharp"; parent = parent.BaseType)
            {
                if (!types.All(t => DerivesFrom(t, parent))) continue;
                group.Key.Type = parent;
                if (parent != original) changes.Add($"merged reference type {original.FullName} -> {parent.FullName}");
                break;
            }
        }
    }

    // A cmov can merge the out parameter of TryGetValue with null. The
    // emitter otherwise stores the result as object even at a typed return.
    static void RefineNullableReturn(MethodAnalysisContext context, List<string> changes)
    {
        if (context.IsVoid || context.ReturnType.IsValueType || context.ReturnType.FullName == "System.Object") return;
        var code = context.ControlFlowGraph!.Instructions.ToArray();
        foreach (var ret in code.Where(i => i.OpCode == OpCode.Return))
        {
            if (ret.Operands is not [LocalVariable { Type.FullName: "System.Object", IsThis: false } result])
                continue;
            var defs = code.Where(i => i.Destination == result).ToArray();
            if (defs.Length != 2 || defs.Any(i => i.Index != -1 || i.OpCode != OpCode.Move) ||
                !defs.Any(i => i.Operands[1] is Immediate { Value: 0 }) ||
                !defs.Any(i => i.Operands[1] is LocalVariable source && source.Type == context.ReturnType &&
                    code.Any(c => c.OpCode == OpCode.Call && c.Operands is [
                        ConcreteGenericMethodAnalysisContext { Name: "TryGetValue",
                            BaseMethodContext.DeclaringType.FullName: "System.Collections.Generic.Dictionary`2" },
                        _, _, _, AddressOf { Target: var output }] && output == source))) continue;
            result.Type = context.ReturnType;
            changes.Add($"restored nullable dictionary return {result.Type.FullName}");
        }
    }

    static void RecoverProperty(Instruction ins, MethodAnalysisContext context, List<string> changes)
    {
        if (ins.OpCode != OpCode.Move) return;
        bool store = ins.Operands[0] is FieldReference;
        if (ins.Operands[store ? 0 : 1] is not FieldReference { Container: null } field ||
            field.Field.IsStatic || field.Field.DeclaringType == context.DeclaringType ||
            (field.Field.Attributes & FieldAttributes.FieldAccessMask) != FieldAttributes.Private) return;
        string name = field.Field.Name;
        const string suffix = ">k__BackingField";
        if (!name.StartsWith('<') || !name.EndsWith(suffix, StringComparison.Ordinal)) return;
        var accessor = (store ? "set_" : "get_") + name[1..^suffix.Length];
        var matches = field.Field.DeclaringType.Methods.Where(m => m.Name == accessor &&
            !m.IsStatic && !m.IsVirtual && ((m.Attributes & MethodAttributes.MemberAccessMask) == MethodAttributes.Public ||
            ((m.Attributes & MethodAttributes.MemberAccessMask) == MethodAttributes.Assembly &&
             m.DeclaringType?.DeclaringAssembly == context.DeclaringType?.DeclaringAssembly)) &&
            (store ? m.IsVoid && m.Parameters.Count == 1 && m.Parameters[0].ParameterType == field.Field.FieldType :
                m.Parameters.Count == 0 && m.ReturnType == field.Field.FieldType)).ToArray();
        if (matches.Length != 1) return;
        if (store)
        {
            ins.OpCode = OpCode.CallVoid;
            ins.SetOperands(matches[0], field.Local, ins.Operands[1]);
        }
        else if (ins.Operands[0] is LocalVariable result)
        {
            ins.OpCode = OpCode.Call;
            ins.SetOperands(matches[0], result, field.Local);
        }
        else return;
        changes.Add($"auto-property {matches[0].FullName}");
    }

    // Win64 advances a pointer through a reference array by one pointer
    // per iteration. Preserve the loop, turning the cursor into an index
    // only when every use is either a dereference or the same +8 stride.
    static void RecoverArrayCursors(MethodAnalysisContext context, List<string> changes)
    {
        var code = context.ControlFlowGraph!.Instructions;
        foreach (var test in code)
        {
            if (test.OpCode != OpCode.CheckGreaterOrEqual ||
                test.Operands is not [_, LocalVariable bound, ArrayLength length]) continue;
            var defs = code.Where(i => ReferenceEquals(i.Destination, bound)).ToArray();
            if (defs.Length != 2 || defs.Any(i => i.OpCode != OpCode.Move) ||
                !defs.Any(i => i.Operands[1] is Immediate { Value: 0 })) continue;
            var counter = defs.Select(i => i.Operands[1]).OfType<LocalVariable>().FirstOrDefault();
            if (counter == null || counter.IsThis || bound.IsThis) continue;
            // The SSA merge may inherit a stale reference type from a cold
            // exception block. Require the same array and the exact 0..len loop.
            if ((counter.Type != null || bound.Type != null) &&
                !code.Any(i => i.OpCode == OpCode.CheckGreaterOrEqual &&
                    i.Operands is [_, LocalVariable tested, ArrayLength limit] &&
                    tested == counter && limit.Array == length.Array)) continue;
            var writes = code.Where(i => ReferenceEquals(i.Destination, counter)).ToArray();
            if (writes.Length != 2 || !writes.Any(i => i.OpCode == OpCode.Move && i.Operands[1] is Immediate { Value: 0 }) ||
                !writes.Any(i => i.OpCode == OpCode.Add && ReferenceEquals(i.Operands[1],counter) &&
                    i.Operands[2] is Immediate { Value: 1 })) continue;
            bound.Type = counter.Type = context.AppContext.SystemTypes.SystemInt32Type;
            changes.Add("array length loop counter");
        }
        foreach (var start in code)
        {
            if (start.OpCode != OpCode.Add || start.Operands is not [
                LocalVariable cursor, LocalVariable { Type: SzArrayTypeAnalysisContext
                { ElementType: { IsValueType: false } } } array, Immediate { Value: 32 }]) continue;
            List<(Instruction Op, int Slot)> loads = [];
            Instruction? advance = null;
            bool safe = true;
            foreach (var ins in code)
            {
                if (ins == start) continue;
                if (ins.OpCode == OpCode.Add && ins.Operands is [var dest, var source, Immediate { Value: 8 }] &&
                    ReferenceEquals(cursor, dest) && ReferenceEquals(cursor, source) && advance == null)
                {
                    advance = ins;
                    continue;
                }
                for (var idx = 0; idx < ins.Operands.Count; idx++)
                {
                    var op = ins.Operands[idx];
                    if (op is MemoryOperand { Base: LocalVariable ptr, Index: null, Addend: 0, Scale: 0 }
                        && ptr == cursor && idx > 0) loads.Add((ins,idx));
                    else if (ReferenceEquals(op,cursor) ||
                        op is MemoryOperand mem && (ReferenceEquals(mem.Base,cursor) || ReferenceEquals(mem.Index,cursor)) ||
                        op is AddressOf address && ReferenceEquals(address.Target,cursor))
                        safe = false;
                }
            }
            if (!safe || loads.Count == 0 || advance == null) continue;
            start.OpCode = OpCode.Move;
            start.SetOperands(cursor, new Immediate(0));
            cursor.Type = context.AppContext.SystemTypes.SystemInt32Type;
            advance.SetOperand(2, new Immediate(1));
            foreach (var (op,slot) in loads) op.SetOperand(slot,new ArrayAccess(array,cursor));
            changes.Add($"reference array cursor {array.Type!.FullName}, {loads.Count} loads");
        }
    }

    static FieldReference? InlineField(MemoryOperand memory)
    {
        if (memory is not { Index: null, Scale: 0, Addend: > 0, Base: LocalVariable { Type: { } type } obj }
            || type.IsValueType || type.DeclaringAssembly.Name != "Assembly-CSharp") return null;
        for (var owner = type; owner != null && owner.DeclaringAssembly.Name == "Assembly-CSharp"; owner = owner.BaseType)
        {
            var field = owner.Fields.Where(f => InstanceStorage(f) && f.Offset <= memory.Addend)
                .OrderByDescending(f => f.Offset).FirstOrDefault();
            if (field == null) continue;
            var inner = field.FieldType;
            if (field.Offset == memory.Addend && (!inner.IsValueType || inner.IsEnumType ||
                inner.FullName is "System.Single" or "System.Int32" or "System.Boolean" or "System.Double" or "System.Int64") &&
                (owner.Attributes & TypeAttributes.ExplicitLayout) == 0)
                return new(field, obj, (int)memory.Addend);
            if (!inner.IsValueType || inner.IsEnumType || inner.GenericParameters.Count > 0 ||
                inner.DeclaringAssembly.Name != "Assembly-CSharp" || (inner.Attributes & TypeAttributes.ExplicitLayout) != 0)
                return null;
            var fields = inner.Fields.Where(f => InstanceStorage(f) &&
                f.Offset == memory.Addend - field.Offset).Take(2).ToArray();
            if (fields.Length != 1) return null;
            return new(fields[0], obj, (int)memory.Addend) { Container = field };
        }
        return null;
    }

    // Reconstruct the closed managed type for shared generic native bodies.
    // Only propagate to a single definition, never a merged control-flow local.
    static void RefineTypes(MethodAnalysisContext context, List<string> changes)
    {
        var code = context.ControlFlowGraph!.Instructions.ToArray();
        var defs = code.Where(i => i.Destination is LocalVariable)
            .ToLookup(i => (LocalVariable)i.Destination!);
        bool modified;
        void Refine(LocalVariable dest, TypeAnalysisContext? exact)
        {
            if (dest.IsThis || dest.IsMethodInfo || exact == null || defs[dest].Count() > 1 ||
                exact.FullName == dest.Type?.FullName || exact.FullName == "System.Void" || exact.IsValueType) return;
            if (dest.Type is { } original && original.FullName != "System.Object")
            {
                if (original is GenericInstanceTypeAnalysisContext shared &&
                    exact is GenericInstanceTypeAnalysisContext typed && shared.GenericType == typed.GenericType)
                {
                    if (!shared.GenericArguments.Zip(typed.GenericArguments).All(pair =>
                        pair.First.FullName == pair.Second.FullName ||
                        pair.First.FullName == "System.Object" && !pair.Second.IsValueType)) return;
                }
                else
                {
                    if (original.FullName != "UnityEngine.Object") return;
                    var parent = exact.BaseType;
                    while (parent != null && parent != original) parent = parent.BaseType;
                    if (parent == null) return;
                }
            }
            dest.Type = exact;
            modified = true;
        }

        // A native block need not occur before the block that reads its result.
        for (int pass = 0; pass < 6; ++pass)
        {
            modified = false;
            foreach (var ins in code)
            {
                for (int n = 0; n < ins.Operands.Count; n++)
                    if (ins.Operands[n] is MemoryOperand mem && InlineField(mem) is { } resolved)
                    {
                        ins.SetOperand(n, resolved);
                        changes.Add($"field {resolved.Container?.Name ?? resolved.Field.DeclaringType.Name}.{resolved.Field.Name} @ {mem.Addend:X}");
                        modified = true;
                    }
                if (ins.OpCode == OpCode.Move && ins.Operands is [LocalVariable dest, var source] &&
                    source is ArrayAccess or FieldReference)
                    Refine(dest, OperandType(source));
                if (ins.OpCode != OpCode.Call || ins.Operands is not [_, LocalVariable result, var receiver, ..])
                    continue;
                if (ins.Operands[0] is ConcreteGenericMethodAnalysisContext shared)
                {
                    if (shared is { IsStatic: true, Name: "FirstOrDefault", DeclaringType.FullName: "System.Linq.Enumerable" } &&
                        shared.MethodGenericParameters is [{ FullName: "System.Object" }] &&
                        ins.Operands.Count == 4 && OperandType(receiver) is GenericInstanceTypeAnalysisContext
                            { GenericType.FullName: "System.Collections.Generic.List`1", GenericArguments: [var element] } &&
                        !element.IsValueType && element.FullName != "System.Object" &&
                        OperandType(ins.Operands[3]) is GenericInstanceTypeAnalysisContext
                            { GenericType.FullName: "System.Func`2", GenericArguments: [var arg, { FullName: "System.Boolean" }] } &&
                        arg == element && shared.BaseMethodContext.Parameters.Count == 2)
                    {
                        shared = new ConcreteGenericMethodAnalysisContext(shared.BaseMethodContext, [], [element]);
                        ins.SetOperand(0, shared);
                        changes.Add($"Enumerable.FirstOrDefault<{element.FullName}> from collection and predicate");
                    }
                    else if (!shared.IsStatic && OperandType(receiver) is GenericInstanceTypeAnalysisContext exact &&
                        exact.GenericType == shared.BaseMethodContext.DeclaringType &&
                        shared.DeclaringType?.FullName != exact.FullName && shared.BaseMethodContext.GenericParameters.Count == 0)
                    {
                        shared = new ConcreteGenericMethodAnalysisContext(shared.BaseMethodContext, exact.GenericArguments, []);
                        ins.SetOperand(0, shared);
                        changes.Add($"closed instance method {exact.FullName}::{shared.Name}");
                    }
                    if (shared.Name == "TryGetValue" && shared.TypeGenericParameters is [_, var valueType] &&
                        shared.BaseMethodContext.DeclaringType?.FullName == "System.Collections.Generic.Dictionary`2" &&
                        ins.Operands is [_, _, _, _, AddressOf { Target: LocalVariable local }])
                        Refine(local, valueType);
                    Refine(result, shared.ReturnType);
                }
                else if (ins.Operands is [Immediate addr, _, AddressOf { Target: LocalVariable temp }, var instance] &&
                    OperandType(instance) is GenericInstanceTypeAnalysisContext coll &&
                    coll.GenericType.FullName is "System.Collections.Generic.Dictionary`2" or "System.Collections.Generic.List`1" &&
                    context.AppContext.MethodsByAddress.TryGetValue(addr.UnsignedValue, out var methods))
                {
                    // Win64 returns the enumerator by writing into the first argument.
                    var target = methods.OfType<ConcreteGenericMethodAnalysisContext>()
                        .Select(m => m.BaseMethodContext).Distinct().SingleOrDefault(m =>
                            m.DeclaringType == coll.GenericType && m.Name == "GetEnumerator" &&
                            !m.IsStatic && m.Parameters.Count == 0);
                    if (target == null || code.Any(i => i != ins && i.Operands.Contains(result))) continue;
                    var closed = new ConcreteGenericMethodAnalysisContext(target, coll.GenericArguments, []);
                    if (closed.ReturnType is not GenericInstanceTypeAnalysisContext enumerator ||
                        !enumerator.IsValueType || temp.Type != null &&
                        (temp.Type is not GenericInstanceTypeAnalysisContext storage ||
                        enumerator.GenericType != storage.GenericType)) continue;
                    temp.Type = enumerator;
                    ins.SetOperands(closed, temp, instance);
                    changes.Add($"Win64 GetEnumerator {coll.FullName}");
                    modified = true;
                }
            }
            if (!modified) break;
        }
    }

    public static void Recover(MethodAnalysisContext context, List<string> changes)
    {
        MergeTypes(context, changes);
        RecoverArrayCursors(context, changes);
        RefineTypes(context, changes);
        Inlined.RecoverListAppend(context, changes);
        var allocations = context.ControlFlowGraph!.Instructions
            .Where(i => i.OpCode == OpCode.Newobj && i.Operands is [LocalVariable, TypeAnalysisContext])
            .ToLookup(i => (LocalVariable)i.Operands[0]);
        foreach (var ins in context.ControlFlowGraph!.Instructions)
        {
            if (ins.Destination is LocalVariable { Type: null } logical &&
                ins.OpCode is OpCode.Not or OpCode.Or or OpCode.And or OpCode.Xor &&
                ins.Operands.Skip(1).All(op => OperandType(op)?.FullName == "System.Boolean"))
                logical.Type = context.AppContext.SystemTypes.SystemBooleanType;
            RecoverProperty(ins, context, changes);
            if (!ins.IsCall) continue;
            var receiverIndex = ins.OpCode == OpCode.Call ? 2 : 1;
            if (ins.OpCode == OpCode.CallVoid && ins.Operands[0] is ConcreteGenericMethodAnalysisContext { IsStatic: false } shared &&
                ins.Operands.Count > receiverIndex &&
                OperandType(ins.Operands[receiverIndex]) is GenericInstanceTypeAnalysisContext exact &&
                shared.BaseMethodContext.DeclaringType == exact.GenericType &&
                shared.DeclaringType?.FullName != exact.FullName && shared.MethodGenericParameters.Count == 0 &&
                shared.BaseMethodContext.GenericParameters.Count == 0)
            {
                ins.SetOperand(0, new ConcreteGenericMethodAnalysisContext(shared.BaseMethodContext,
                    exact.GenericArguments, []));
                changes.Add($"closed instance method {exact.FullName}::{shared.Name}");
            }
            if (ins.Operands[0] is not Immediate address) continue;
            var args = ins.Operands;
            if (address.UnsignedValue == InvokeInterface0 && ins.OpCode == OpCode.Call &&
                args.Count >= 5 && args[2] is Immediate slot && args[3] is TypeAnalysisContext { IsInterface: true } iface &&
                OperandType(args[4]) == iface)
            {
                var candidates = iface.Methods.Where(m => m.Definition?.slot == slot.Value && m.IsVoid &&
                    !m.IsStatic && m.Parameters.Count == 0).ToArray();
                if (candidates.Length != 1) continue;
                var receiver = args[4];
                ins.OpCode = OpCode.CallVoid;
                ins.SetOperands(candidates[0], receiver);
                changes.Add($"interface slot {slot.Value} -> {candidates[0].FullName}");
                continue;
            }
            if (!context.AppContext.MethodsByAddress.TryGetValue(address.UnsignedValue, out var methods))
                continue;
            if (ins.OpCode == OpCode.CallVoid && args.Count >= 3 &&
                args[1] is LocalVariable receiverLocal && args[2] is Immediate { Value: 0 } &&
                allocations[receiverLocal].Count() == 1 && allocations[receiverLocal].First().Operands[1]
                    is TypeAnalysisContext allocated && allocated == receiverLocal.Type)
            {
                var allocatedCtor = allocated.Methods.SingleOrDefault(m => m.Name == ".ctor" && !m.IsStatic &&
                    m.Parameters.Count == 0 && (m.UnderlyingPointer == address.UnsignedValue ||
                        IsConstructorThunk(m, address.UnsignedValue)));
                if (allocatedCtor == null) continue;
                ins.SetOperands(allocatedCtor, receiverLocal);
                changes.Add($"allocation constructor {allocatedCtor.FullName}");
            }
            else if (ins.OpCode == OpCode.CallVoid && context.Name == ".ctor" &&
                args.Count >= 2 && args[1] is LocalVariable { IsThis: true } &&
                context.DeclaringType?.BaseType is { FullName: "System.Object" } parent)
            {
                var baseCtor = parent.Methods.SingleOrDefault(m => m.Name == ".ctor" && m.Parameters.Count == 0 &&
                    m.UnderlyingPointer == address.UnsignedValue);
                if (baseCtor == null) continue;
                ins.SetOperands(baseCtor, args[1]);
                changes.Add($"base constructor @ {baseCtor.Rva:X}");
            }
            else if (ins.OpCode == OpCode.Call && args.Count >= 3 && OperandType(args[1]) is { } result &&
                     OperandType(args[2]) is { } source && methods.Count < 64)
            {
                var candidates = methods.Where(m => m.Name is "op_Implicit" or "op_Explicit" && m.IsStatic &&
                    m.Parameters.Count == 1 && m.Parameters[0].ParameterType == source &&
                    m.ReturnType == result).Take(2).ToArray();
                if (candidates.Length != 1) continue;
                ins.SetOperand(0, candidates[0]);
                changes.Add($"conversion {source.FullName} -> {result.FullName}");
            }
        }
        Inlined.RecoverResourceKeys(context, changes);
        RefineNullableReturn(context, changes);
        Inlined.RecoverPlantResources(context, changes);
        Inlined.RecoverSkinLoading(context, changes);
        Inlined.RecoverMenus(context, changes);
        if (context.Rva is 0x774D10 or 0x77AC50)
        {
            Inlined.RecoverDictionaryPair(context, changes);
            RefineTypes(context, changes);
            Inlined.RecoverAssetFactory(context, changes);
            Inlined.RemoveUnusedMerges(context, changes);
        }
    }

    // Some parameterless constructors are reduced to clearing MethodInfo
    // followed by a direct tail jump to the empty base constructor.
    internal static bool IsConstructorThunk(MethodAnalysisContext m, ulong target)
    {
        if (m.UnderlyingPointer == 0 || m.RawBytes.Length < 7) return false;
        var data = m.RawBytes.ToArray();
        return (data[0] == 0x33 || data[0] == 0x31) && data[1] == 0xD2 && data[2] == 0xE9 &&
            (long)m.UnderlyingPointer + 7 + BitConverter.ToInt32(data,3) == (long)target;
    }
}
