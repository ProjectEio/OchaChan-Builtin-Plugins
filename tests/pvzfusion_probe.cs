using System.Buffers.Binary;
using System.Reflection.Emit;
using System.Reflection.PortableExecutable;
using System.Text.Json;
using AsmResolver.DotNet;
using AsmResolver.PE.DotNet.Cil;

// Run isolated arithmetic CIL from the output PE. Keep the original opcodes,
// branches, locals and arguments. Only relocate the selected data fields and calls
// between the selected methods. No Unity assembly or initializer is loaded.
public sealed class Probe
{
    public int theAttackDamage;
    public int theStatus;
    public float eventCooldown;

    // Invoke the recovered generic definition from Core with the actual
    // enum types in Assembly-CSharp. CoreModule supplies type metadata only.
    public static void EnumValues(string directory)
    {
        var context = new System.Runtime.Loader.AssemblyLoadContext("fusion-enums", isCollectible: true);
        try
        {
            System.Reflection.Assembly Load(string file) => context.LoadFromAssemblyPath(
                Path.GetFullPath(Path.Combine(directory, "managed", file + ".dll")));
            var unity = Load("UnityEngine.CoreModule");
            var core = Load("Core");
            var game = Load("Assembly-CSharp");
            var lawn = core.GetType("Core.Lawnf", true)!;
            const System.Reflection.BindingFlags flags = System.Reflection.BindingFlags.Static |
                System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.NonPublic;
            // JIT loads the whole local signature. An unused IL2CPP placeholder
            // such as System.Int32Enum can prevent even the first instruction.
            var dict = lawn.GetMethod("GetDict", flags)!.MakeGenericMethod(
                core.GetType("Core.MaterialType", true)!, unity.GetType("UnityEngine.Material", true)!);
            if (dict.GetMethodBody()!.LocalVariables.Count == 0)
                throw new InvalidDataException("Missing generic resource loader body");
            var method = lawn.GetMethod("GetEnumValues", flags)!;
            var counts = new Dictionary<string, int>();
            foreach (var name in new[] { "NewTravel.PlantType", "PlantType", "ZombieType" })
            {
                var type = game.GetType(name, true)!;
                var expected = Enum.GetValues(type);
                var actual = method.MakeGenericMethod(type).Invoke(null, null) as Array;
                if (actual == null || actual.GetType() != expected.GetType() ||
                    !actual.Cast<object>().SequenceEqual(expected.Cast<object>()))
                    throw new InvalidDataException($"Unexpected enum data for {name}");
                counts.Add(name, actual.Length);
            }
            Console.WriteLine(JsonSerializer.Serialize(counts));
        }
        finally { context.Unload(); }
    }

    static readonly HashSet<string> NumericOps = [
        "ldarg.0", "ldarg", "ldloc", "stloc", "ldc.i4", "ldc.r4", "mul", "add",
        "sub", "conv.r4", "conv.i4", "br", "brtrue", "ceq", "ret", "nop",
        "conv.r8", "clt.un", "clt", "cgt", "dup", "and", "or", "ldc.i4.0"
    ];

    static Type Primitive(string type) => type switch
    {
        "System.Int32" or "ZombieStatus" => typeof(int),
        "System.Boolean" => typeof(bool),
        "System.Single" => typeof(float),
        "System.Void" => typeof(void),
        "System.Object" => typeof(object),
        "PeaShooterZ" or "CherryShooterZ" or "Zombie" or "GridSystem" or
            "InGameTool" or "RhythmGame.NoteJudgeSystem" => typeof(Probe),
        _ => throw new InvalidDataException(type)
    };

    // Follow the serialized CIL up to the first runtime-dependent enum
    // lookup. Capture exactly what each fixed LoadPlant call would receive.
    public static void SkinCalls(string directory)
    {
        var module = ModuleDefinition.FromFile(Path.Combine(directory, "managed", "Assembly-CSharp.dll"));
        var method = module.GetAllTypes().SelectMany(t => t.Methods)
            .Single(m => m.FullName == "System.Void ResourcesManager::LoadNormalSkin()");
        var code = method.CilMethodBody!.Instructions;
        var offsets = code.Select((op, i) => (op.Offset, i)).ToDictionary(p => p.Offset, p => p.i);
        var stack = new Stack<object>();
        object self = new();
        var seen = new HashSet<int>();
        int pc = 0;
        while (seen.Add(pc))
        {
            var op = code[pc++];
            switch (op.OpCode.Mnemonic)
            {
                case "nop": break;
                case "br":
                case "br.s": pc = offsets[((AsmResolver.PE.DotNet.Cil.ICilLabel)op.Operand!).Offset]; break;
                case "ldarg.0": stack.Push(self); break;
                case "ldc.i4": stack.Push((int)op.Operand!); break;
                case "ldstr": stack.Push((string)op.Operand!); break;
                case "call" when op.Operand is IMethodDescriptor called:
                    if (called.FullName == "!!0[] Core.Lawnf::GetEnumValues<NewTravel.PlantType>()" && stack.Count == 0) return;
                    if (called.FullName != "System.Void ResourcesManager::LoadPlant(PlantType, System.String, System.String, System.String)" ||
                        stack.Count != 5) throw new InvalidDataException(op.ToString());
                    var preview = (string)stack.Pop();
                    var prefab = (string)stack.Pop();
                    var path = (string)stack.Pop();
                    var id = (int)stack.Pop();
                    if (stack.Pop() != self) throw new InvalidDataException("Wrong LoadPlant receiver");
                    Console.WriteLine(JsonSerializer.Serialize(new object[] { id, path, prefab, preview }));
                    break;
                default: throw new InvalidDataException(op.ToString());
            }
        }
        throw new InvalidDataException("Loop in the constant resource section");
    }

    public static void Run(string directory)
    {
        var dll = Path.Combine(directory, "managed", "Assembly-CSharp.dll");
        var module = ModuleDefinition.FromFile(dll);
        using var pe = new PEReader(File.OpenRead(dll));
        var rows = File.ReadLines(Path.Combine(directory, "methods.jsonl"))
            .Select(s => JsonSerializer.Deserialize<Recovery>(s)!).Where(r => r.Status == "il-verified").ToList();
        var linked = new Dictionary<string, DynamicMethod>();
        DynamicMethod Compile(string method)
        {
            var row = rows.Single(r => r.Method == method);
            var m = module.GetAllTypes().SelectMany(t => t.Methods).Single(m => m.FullName == row.Signature);
            var body = m.CilMethodBody!;
            var args = m.Signature!.ParameterTypes.Select(p => Primitive(p.FullName)).ToList();
            if (!m.IsStatic) args.Insert(0, typeof(Probe));
            var fn = new DynamicMethod(method, Primitive(m.Signature.ReturnType.FullName), args.ToArray());
            var info = fn.GetDynamicILInfo();
            var locals = SignatureHelper.GetLocalVarSigHelper();
            foreach (var v in body.LocalVariables) locals.AddArgument(Primitive(v.VariableType.FullName));
            info.SetLocalSignature(locals.GetSignature());
            var code = System.Reflection.Metadata.PEReaderExtensions.GetMethodBody(pe, (int)m.MethodBody!.Address!.Rva).GetILBytes()!;
            foreach (var op in body.Instructions)
            {
                if (NumericOps.Contains(op.OpCode.Mnemonic!)) continue;
                int token;
                if (op.OpCode == CilOpCodes.Call && op.Operand is IMethodDescriptor callee)
                    token = info.GetTokenFor(linked[callee.FullName]);
                else if ((op.OpCode == CilOpCodes.Ldfld || op.OpCode == CilOpCodes.Stfld) &&
                         op.Operand is IFieldDescriptor f && (f.DeclaringType?.FullName, f.Name?.ToString()) is
                             ("Zombie", "theAttackDamage" or "theStatus") or ("InGameTool", "eventCooldown"))
                    token = info.GetTokenFor(typeof(Probe).GetField(f.Name!.ToString())!.FieldHandle);
                else throw new InvalidDataException(op.ToString());
                BinaryPrimitives.WriteInt32LittleEndian(code.AsSpan(op.Offset + 1), token);
            }
            info.SetCode(code, body.MaxStack);
            linked.Add(m.FullName, fn);
            return fn;
        }
        var col = Compile("Lawnf::GetBoxXFromColumn").CreateDelegate<Func<int,float>>();
        var width = Compile("GridSystem::get_ColumnWidth").CreateDelegate<Func<Probe,float>>();
        var left = Compile("GridSystem::get_GridMinX").CreateDelegate<Func<Probe,float>>();
        var pea = Compile("PeaShooterZ::GetBulletDamage").CreateDelegate<Func<Probe,int>>();
        var cherry = Compile("CherryShooterZ::GetBulletDamage").CreateDelegate<Func<Probe,int>>();
        var change = Compile("Zombie::ChangeStatus").CreateDelegate<Action<Probe,int>>();
        var cooldown = Compile("InGameTool::ResolveCooldown").CreateDelegate<Func<Probe,float,float>>();
        var early = Compile("RhythmGame.NoteJudgeSystem::JudgeHoldReleasedEarly").CreateDelegate<Func<Probe,float,float,bool>>();
        float[] edge = [0f, -0f, float.PositiveInfinity, float.NegativeInfinity, float.NaN, float.Epsilon,
            -float.Epsilon, float.MaxValue, -float.MaxValue, 0.1f, MathF.BitIncrement(0.1f), MathF.BitDecrement(0.1f)];
        var p = new Probe();
        for (int i = -64; i < 64; ++i)
        {
            p.theAttackDamage = i * 17;
            p.theStatus = i & 3;
            change(p, i);
            var t = i + 64;
            p.eventCooldown = t < edge.Length ? edge[t] : i / 8f;
            float release = t < edge.Length ? edge[(t + 5) % edge.Length] : i / 16f;
            float end = t < edge.Length ? edge[t] : (i / 16f) + (t % 3 - 1) / 8f + 0.1f;
            Console.WriteLine(JsonSerializer.Serialize(new[] { i, BitConverter.SingleToInt32Bits(col(i)),
                BitConverter.SingleToInt32Bits(width(p)), BitConverter.SingleToInt32Bits(left(p)),
                pea(p), cherry(p), p.theStatus, BitConverter.SingleToInt32Bits(cooldown(p, release)),
                early(p, release, end) ? 1 : 0, BitConverter.SingleToInt32Bits(p.eventCooldown),
                BitConverter.SingleToInt32Bits(release), BitConverter.SingleToInt32Bits(end) }));
        }
    }
}
