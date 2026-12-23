using System.Collections.Concurrent;
using System.Text.Json;
using AsmResolver.DotNet;
using AsmResolver.PE.DotNet.Cil;
using AssetRipper.CIL;
using AssetRipper.Primitives;
using Cpp2IL.Core;
using Cpp2IL.Core.Model.Contexts;
using Cpp2IL.Core.OutputFormats;
using Iced.Intel;
using Flags = System.Reflection.MethodAttributes;

if (args is ["probe", var input])
{
    Probe.Run(input);
    return;
}
if (args is ["skin-calls", var source])
{
    Probe.SkinCalls(source);
    return;
}
if (args is ["enum-values", var enumSource])
{
    Probe.EnumValues(enumSource);
    return;
}
if (args is ["verify", var directory])
{
    Audit.Run(directory);
    return;
}
if (args.Length != 4)
    throw new ArgumentException("Expected DLL, metadata, output and smoke/all mode");
var output = Path.GetFullPath(args[2]);
Directory.CreateDirectory(output);
Cpp2IlApi.Init(Path.Combine(output, Guid.NewGuid().ToString("N")));
Cpp2IlApi.InitializeLibCpp2Il(args[0], args[1], UnityVersion.Parse("2022.3.62f1"));
// The original skin loader and challenge spawner exceed Cpp2IL's 30 KB limit.
MethodAnalysisContext.MaxMethodSizeBytes = 65536;
Console.WriteLine($"Cpp2IL loaded {Cpp2IlApi.CurrentAppContext.Assemblies.Count} assemblies");
Inlined.Prepare(Cpp2IlApi.CurrentAppContext);
var backend = new FusionRecovery(args[3] == "smoke", output);
backend.DoOutput(Cpp2IlApi.CurrentAppContext, Path.Combine(output, "managed"));
backend.Report(output);
Audit.Run(output);

sealed record GameCall(string Assembly, string Signature);
sealed record Recovery(string Assembly, uint Token, ulong Rva, string Method, string Signature, string Status,
                       string Detail, int Instructions, string[] Warnings)
{
    public string[] Changes { get; init; } = [];
    public string[] Calls { get; init; } = [];
    public GameCall[] GameCalls { get; init; } = [];
}

sealed class FusionRecovery(bool smoke, string outputRoot) : AsmResolverDllOutputFormatIlRecovery
{
    public override string OutputFormatId => "fusion_il";
    public override string OutputFormatName => "Fusion 4.2 managed recovery";
    readonly ConcurrentBag<Recovery> rows = new();
    internal static bool IsGame(string? name) => name is "Assembly-CSharp" or "Core" or "NewPVZ";
    internal static readonly HashSet<string> Focus = [
        "Core.GameMaterial::GetMaterial", "Core.Lawnf::GetEnumValues",
        "Core.Lawnf::GetDict",
        "NewPVZ.GameLevel.PlayerSaveDirectory::GetDirectory",
        "ResourcesManager::LoadSkin", "BaseBulletMovement::.ctor", "Bullet_basketball::.ctor",
        "GameLevel.ScratchOffLevelData::.ctor",
        "GridSystem::.ctor", "ResourcesManager::LoadPlant", "ResourcesManager::LoadBullet",
        "ResourcesManager::LoadGridItem", "ResourcesManager::LoadNormalSkin", "BaseMenu::set_Interactable",
        "SoundManager::.ctor", "MusicUpdater::.ctor", "UI.UIConfig::.ctor", "CamaraFollowMouse::ResetCamera",
        "UIResourcesLoader::Push", "UIResourcesLoader::SetThisMenuDisable",
        "PlantDataAsset::CreateRuntimeData", "ZombieDataAsset::CreateRuntimeData",
        "PlantDataAsset::get_PlantType", "ZombieDataAsset::get_ZombieType",
        "InGameTool::ResolveCooldown", "RhythmGame.NoteJudgeSystem::JudgeHoldReleasedEarly",
        "CustomIZManager::.ctor", "UIResourcesLoader::PopAll", "UIResourcesLoader::Pop",
        "GameAPP::Update", "GameAPP::LoadResources", "UIMgr::EnterMainMenu", "LayerMaskMgr::InitLayer",
        "ResourcesManager::.ctor", "GameConfig::.ctor", "UIResourcesLoader::.ctor", "BoardSpawner::.ctor",
        "PlantDataManager::Init", "ZombieDataManager::LoadData", "ExploreDataManager::LoadData",
        "GameAPP::Awake", "GameAPP::Start", "Board::Awake", "Board::Start", "Board::Update",
        "Plant::Awake", "Plant::Start", "Zombie::Awake", "Zombie::Start", "Zombie::ChangeStatus",
        "GridSystem::get_ColumnWidth", "GridSystem::get_GridMinX", "Lawnf::GetBoxXFromColumn",
        "CherryShooterZ::GetBulletDamage", "PeaShooterZ::GetBulletDamage", "GoldBungiZombie::Blocked"
    ];

    // IL2CPP can fold accessors and public APIs onto the same implementation.
    // Only resolve a direct call when there is exactly one public equivalent
    // on the same Unity type with an identical address and signature.
    static void ResolveAliases(MethodAnalysisContext context, List<string> changes)
    {
        foreach (var instruction in context.ControlFlowGraph!.Instructions)
        {
            if (!instruction.IsCall || instruction.Operands[0] is not MethodAnalysisContext target ||
                target.DeclaringType is not { } type || !type.DeclaringAssembly.Name.StartsWith("UnityEngine.") ||
                target.Definition == null || target.UnderlyingPointer == 0 || target.IsVirtual ||
                (target.Attributes & Flags.MemberAccessMask) == Flags.Public || target.GenericParameters.Count != 0 ||
                !(target.Name.EndsWith("Internal", StringComparison.Ordinal) ||
                  target.Name.EndsWith("Int", StringComparison.Ordinal) ||
                  target.FullName == "UnityEngine.Renderer::SetMaterial")) continue;
            var matches = type.Methods.Where(m => (m.Attributes & Flags.MemberAccessMask) == Flags.Public &&
                !m.IsVirtual && m.IsStatic == target.IsStatic && m.Definition != null &&
                m.UnderlyingPointer == target.UnderlyingPointer && m.GenericParameters.Count == 0 &&
                m.ReturnType == target.ReturnType &&
                (target.Name != "SetMaterial" || m.Name == "set_material") &&
                (!target.Name.EndsWith("Int", StringComparison.Ordinal) ||
                    target.Name == m.Name + "Int") &&
                m.Parameters.Select(p => p.ParameterType).SequenceEqual(target.Parameters.Select(p => p.ParameterType)))
                .Take(2).ToArray();
            if (matches.Length != 1) continue;
            instruction.SetOperand(0, matches[0]);
            changes.Add($"{target.FullName} -> {matches[0].FullName} @ {target.Rva:X}");
        }
    }

    // Some instance methods don't read their receiver. Accept that diagnostic
    // only if the entry block demonstrably discards RCX before any read or call.
    static bool ReceiverUnused(MethodAnalysisContext context)
    {
        if (context.IsStatic || context.ReturnType.IsValueType && context.ReturnType.FullName is not
            ("System.Boolean" or "System.Int32" or "System.Single" or "System.Double" or "System.Void"))
            return false;
        var decoder = Decoder.Create(64, context.RawBytes.ToArray());
        var info = new InstructionInfoFactory();
        for (var n = 0; n < 32; ++n)
        {
            var i = decoder.Decode();
            if (i.Mnemonic == Mnemonic.Ret) return true;
            if (i.FlowControl != FlowControl.Next || i.IsInvalid) return false;
            if (i.Mnemonic == Mnemonic.Xor && i.Op0Register is Register.RCX or Register.ECX &&
                i.Op1Register == i.Op0Register) return true;
            foreach (var r in info.GetInfo(i).GetUsedRegisters())
                if (r.Register.GetFullRegister() == Register.RCX)
                    return r.Access == OpAccess.Write && r.Register == Register.RCX &&
                        i.Op1Kind is OpKind.Immediate32 or OpKind.Immediate64;
        }
        return false;
    }

    protected override void FillMethodBody(MethodDefinition method, MethodAnalysisContext context)
    {
        bool managed = method.IsManagedMethodWithBody();
        // Recover every game assembly in this build. Engine and framework
        // reference assemblies only supply signatures to the verifier.
        var assembly = context.DeclaringType?.DeclaringAssembly.Name;
        if (context.Definition == null || assembly == null || !IsGame(assembly)
            || (smoke && !Focus.Contains(context.FullName)))
        {
            if (managed)
            {
                method.CilMethodBody = new();
                method.CilMethodBody.Instructions.Add(CilOpCodes.Ldnull);
                method.CilMethodBody.Instructions.Add(CilOpCodes.Throw);
            }
            return;
        }
        List<string> changes = [];
        void Record(string status, string detail = "", int count = 0) =>
            rows.Add(new(assembly, context.Definition.token, context.Rva, context.FullName, method.FullName,
                         status, detail, count, context.AnalysisWarnings.ToArray()) { Changes = changes.ToArray() });
        if (!managed)
        {
            Record("external");
            return;
        }
        void Reject(string reason, string detail = "")
        {
            method.CilMethodBody = new();
            method.CilMethodBody.Instructions.Add(CilOpCodes.Ldnull);
            method.CilMethodBody.Instructions.Add(CilOpCodes.Throw);
            Record(reason, detail);
        }
        try
        {
            if (context.UnderlyingPointer == 0) { Reject("no-pointer"); return; }
            context.Analyze();
            if (context.ConvertedIsil.Count == 0) { Reject("no-isil"); return; }
            const string receiverWarning = "'this' local not found (operand: rcx)";
            if (context.AnalysisWarnings.Contains(receiverWarning) && ReceiverUnused(context))
            {
                context.AnalysisWarnings.Remove(receiverWarning);
                changes.Add("unused receiver confirmed in first basic block");
            }
            ResolveAliases(context, changes);
            Inlined.Recover(context, changes);
            UnityCalls.Recover(context, changes);
            bool focus = Focus.Contains(context.FullName);
            if (focus)
            {
                var folder = Path.Combine(outputRoot, "trace");
                Directory.CreateDirectory(folder);
                File.WriteAllLines(Path.Combine(folder, $"{context.Rva:X}.isil"),
                    context.ControlFlowGraph!.Instructions.Select(i => i.ToString()));
            }
            IlGenerator.GenerateIl(context, method);
            var body = method.CilMethodBody!;
            var il = body.Instructions;
            if (focus)
            {
                il.CalculateOffsets();
                File.WriteAllLines(Path.Combine(outputRoot, "trace", $"{context.Rva:X}.il"),
                    il.Select(i => i.ToString()));
            }
            if (il.Count == 0) { Reject("empty"); return; }
            int marker = il.ToList().FindIndex(i => i.Operand is IMethodDescriptor target && target.Name == "NoteDecompilerIssue");
            if (marker >= 0)
            {
                Reject("incomplete", marker == 0 ? "" : il[marker - 1].Operand?.ToString() ?? "");
                return;
            }
            il.CalculateOffsets();
            body.MaxStack = body.ComputeMaxStack();
            Record("candidate", count: il.Count);
        }
        catch (Exception ex)
        {
            Reject("error", ex.GetType().Name + " " + ex.Message);
        }
        finally { context.ReleaseAnalysisData(); }
    }

    public void Report(string output)
    {
        if (rows.IsEmpty) throw new InvalidDataException("No game methods");
        using var writer = File.CreateText(Path.Combine(output, "recovery.jsonl"));
        foreach (var row in rows.OrderBy(r => r.Assembly, StringComparer.Ordinal).ThenBy(r => r.Token))
            writer.WriteLine(JsonSerializer.Serialize(row));
        foreach (var group in rows.GroupBy(r => r.Status))
            Console.WriteLine($"{group.Key} {group.Count()}");
    }
}
