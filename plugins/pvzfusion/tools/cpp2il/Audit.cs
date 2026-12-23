using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text.Json;
using ILVerify;
using AsmResolver.DotNet;
using AsmResolver.DotNet.Signatures;
using Module = AsmResolver.DotNet.ModuleDefinition;

// Supply only assemblies from this conversion, never the host's .NET libraries.
sealed class Audit : IResolver, IDisposable
{
    readonly Dictionary<string, PEReader> readers = new(StringComparer.OrdinalIgnoreCase);
    public PEReader ResolveAssembly(AssemblyNameInfo assembly) => readers.GetValueOrDefault(assembly.Name)!;
    public PEReader ResolveModule(AssemblyNameInfo assembly, string fileName) => null!;
    public void Dispose() { foreach (var r in readers.Values) r.Dispose(); }

    public static void Run(string output)
    {
        var managed = Path.Combine(output, "managed");
        using var resolver = new Audit();
        foreach (var file in Directory.GetFiles(managed, "*.dll"))
            resolver.readers.Add(Path.GetFileNameWithoutExtension(file), new PEReader(File.OpenRead(file)));
        var verifier = new Verifier(resolver);
        verifier.SetSystemModuleName(AssemblyNameInfo.Parse("mscorlib"));
        // Metadata tokens are local to one module and may be reordered by
        // Cpp2IL. Use the module name and full signature in the serialized DLL.
        var types = resolver.readers.Keys.Where(FusionRecovery.IsGame).ToDictionary(
            name => name, name => Module.FromFile(Path.Combine(managed, name + ".dll"))
                .GetAllTypes().ToDictionary(t => t.FullName));
        var methods = types.ToDictionary(kv => kv.Key,
            kv => kv.Value.Values.SelectMany(t => t.Methods).ToLookup(m => m.FullName));
        var comparer = new SignatureComparer();

        GameCall? GameTarget(IMethodDescriptor call)
        {
            // A MemberRef can show <?> for a method parameter and concrete
            // arguments for its declaring type. Resolve against the original
            // open definition by its complete signature, including arity.
            var method = call is AsmResolver.DotNet.MethodSpecification spec ? spec.Method : call;
            if (method?.DeclaringType is not { } type) return null;
            // Array accessors are supplied by the CLR, not the element class.
            if (type is AsmResolver.DotNet.TypeSpecification { Signature: ArrayTypeSignature }) return null;
            if (type is AsmResolver.DotNet.TypeSpecification { Signature: GenericInstanceTypeSignature generic })
                type = generic.GenericType;
            var assembly = type.Scope?.GetAssembly()?.Name?.ToString();
            if (assembly == null || !types.TryGetValue(assembly, out var definitions)) return null;
            if (definitions.TryGetValue(type.FullName, out var declaring))
            {
                var candidates = declaring.Methods.Where(m => m.Name == method.Name &&
                    comparer.Equals(m.Signature, method.Signature)).Take(2).ToArray();
                if (candidates.Length == 1) return new(assembly, candidates[0].FullName);
            }
            return new(assembly, method.FullName);
        }
        using var writer = File.CreateText(Path.Combine(output, "methods.jsonl"));
        using var listing = File.CreateText(Path.Combine(output, "focus.txt"));
        var counters = new Dictionary<string, int>();
        foreach (var line in File.ReadLines(Path.Combine(output, "recovery.jsonl")))
        {
            var row = JsonSerializer.Deserialize<Recovery>(line)!;
            if (row.Status == "candidate")
            {
                var pe = resolver.readers[row.Assembly];
                var matches = methods[row.Assembly][row.Signature].ToArray();
                if (matches.Length != 1) row = row with { Status = "ambiguous" };
                else
                {
                    var m = matches[0];
                    var calls = m.CilMethodBody!.Instructions
                        .Where(i => i.OpCode.OperandType == AsmResolver.PE.DotNet.Cil.CilOperandType.InlineMethod)
                        .Select(i => i.Operand)
                        .OfType<IMethodDescriptor>().ToArray();
                    row = row with {
                        Calls = calls.Select(t => t.FullName).Distinct().ToArray(),
                        GameCalls = calls.Select(GameTarget).OfType<GameCall>().Distinct().ToArray()
                    };
                    var handle = MetadataTokens.MethodDefinitionHandle((int)m.MetadataToken.Rid);
                    try
                    {
                        var errors = verifier.Verify(pe, handle).Select(r => r.Code.ToString()).Distinct().ToArray();
                        row = row with { Status = errors.Length == 0 ? "il-verified" : "invalid-il",
                                         Detail = string.Join(", ", errors) };
                    }
                    catch (Exception ex)
                    {
                        row = row with { Status = "verifier-error", Detail = ex.GetType().Name };
                    }
                    if (FusionRecovery.Focus.Contains(row.Method))
                    {
                        listing.WriteLine($"{row.Method} {row.Status} {row.Detail}");
                        foreach (var op in m.CilMethodBody!.Instructions) listing.WriteLine(op);
                    }
                }
            }
            counters[row.Status] = counters.GetValueOrDefault(row.Status) + 1;
            writer.WriteLine(JsonSerializer.Serialize(row));
        }
        Console.WriteLine(JsonSerializer.Serialize(counters));
    }
}
