using System.Reflection;
using Latticewake.Game.Interop;

namespace Latticewake.Game.Tests.Interop;

/// <summary>Pure managed layout/value test; native-handle integration is root-owned.</summary>
public static class D5ProjectionV1ConsumerContractTests
{
    public static void Run()
    {
        Assembly assembly = typeof(NativeArenaSession).Assembly;
        Type layout = assembly.GetType("Latticewake.Game.Interop.AbiD5ProjectionV1Layout", throwOnError: true)!;
        MethodInfo verify = layout.GetMethod("VerifyManagedLayout", BindingFlags.Static | BindingFlags.NonPublic)
            ?? throw new InvalidOperationException("D5 ABI layout verifier is absent.");
        verify.Invoke(null, null);
        Type raw = assembly.GetType("Latticewake.Game.Interop.NativeD5ProjectionV1", throwOnError: true)!;
        Expect(raw.IsNotPublic && raw.GetFields(BindingFlags.Instance | BindingFlags.NonPublic).Length != 0,
            "the raw D5 ABI mirror must remain an internal marshalling detail");
        Type converterType = assembly.GetType("Latticewake.Game.Interop.NativeD5Projection", throwOnError: true)!;
        MethodInfo convert = converterType.GetMethod("FromNative", BindingFlags.Static | BindingFlags.NonPublic)
            ?? throw new InvalidOperationException("D5 native view converter is absent.");
        MethodInfo copyInto = converterType.GetMethod("CopyFromNative", BindingFlags.Static | BindingFlags.NonPublic)
            ?? throw new InvalidOperationException("D5 reusable native view converter is absent.");
        object rawValue = SampleRaw(assembly, raw);
        var view = (D5SemanticProjectionV1)(convert.Invoke(null, new[] { rawValue })
            ?? throw new InvalidOperationException("D5 native view conversion returned null."));
        Expect(view.Axes.Count == 5 && view.Axes[4].HiddenIn3dProjection && view.Axes[4].Role == 2 &&
            view.Routes[1].MaximumRiskBasisPoints == 22 && view.SeamArrival.DestinationAxes[4] == 5 &&
            view.DimensionCue.Text == 1 && view.Routes[0].Cue.Text == 5 && view.Routes[1].Cue.Text == 4 &&
            view.Transit.Cue.Text == 5 && view.SeamArrival.Cue.Text == 6,
            "public D5 view values preserve source facts and every accessibility cue identity");
        MutateNested(rawValue, "Axis4", "Cue", Cue(assembly, 0, 0, 0, 0));
        Expect(view.Axes[4].Cue.Text == 2,
            "managed projection cue records are copies, not aliases to mutable ABI marshalling storage");
        ExpectRejectedCopyInto(copyInto, BadTop(assembly, raw, "Dimension", 4U), view,
            "a malformed packet must fail before it overwrites the reused copied-view buffer");
        Expect(view.CampaignHash == 12 && view.Axes[4].Cue.Text == 2,
            "a rejected reusable copy must preserve every previously complete managed fact");

        ExpectRejected(convert, BadTop(assembly, raw, "StructSize", 0U), "bad D5 struct size must fail closed");
        ExpectRejected(convert, BadTop(assembly, raw, "AbiVersion", 2U), "bad D5 ABI version must fail closed");
        ExpectRejected(convert, BadTop(assembly, raw, "ReservedMustBeZero", (ushort)1), "top reserved bits must fail closed");
        ExpectRejected(convert, BadTop(assembly, raw, "CampaignHash", 0UL), "zero campaign stamp must fail closed");
        object badRole = SampleRaw(assembly, raw); MutateNested(badRole, "Axis4", "Role", (byte)1);
        ExpectRejected(convert, badRole, "wrong x5 role must fail closed");
        object badAxisBool = SampleRaw(assembly, raw); MutateNested(badAxisBool, "Axis4", "HiddenIn3dProjection", (byte)2);
        ExpectRejected(convert, badAxisBool, "non-boolean axis flag must fail closed");
        object badRouteBool = SampleRaw(assembly, raw); MutateNested(badRouteBool, "Route0", "Ready", 2U);
        ExpectRejected(convert, badRouteBool, "non-boolean route flag must fail closed");
        object badTransitBool = SampleRaw(assembly, raw); SetNested(badTransitBool, "Transit", "InTransit", 2U);
        ExpectRejected(convert, badTransitBool, "non-boolean transit flag must fail closed");
        object badSeamBool = SampleRaw(assembly, raw); SetNested(badSeamBool, "SeamArrival", "Ready", 2U);
        ExpectRejected(convert, badSeamBool, "non-boolean seam flag must fail closed");
    }

    private static object SampleRaw(Assembly assembly, Type rawType)
    {
        Type cueType = assembly.GetType("Latticewake.Game.Interop.NativeD5AccessibleCueV1", true)!;
        Type axisType = assembly.GetType("Latticewake.Game.Interop.NativeD5AxisDisclosureV1", true)!;
        Type routeType = assembly.GetType("Latticewake.Game.Interop.NativeD5RouteDisclosureV1", true)!;
        Type transitType = assembly.GetType("Latticewake.Game.Interop.NativeD5TransitDisclosureV1", true)!;
        Type seamType = assembly.GetType("Latticewake.Game.Interop.NativeD5SeamArrivalDisclosureV1", true)!;
        object raw = Activator.CreateInstance(rawType)!;
        Set(raw, "StructSize", 528U); Set(raw, "AbiVersion", 1U); Set(raw, "SourceGeneration", 11UL);
        Set(raw, "CampaignHash", 12UL); Set(raw, "D5AuthorityHead", 13UL); Set(raw, "Tick", 10UL);
        Set(raw, "D4AnchorDigest", 14UL); Set(raw, "D4CompletionDigest", 15UL); Set(raw, "PolicyDigest", 16UL);
        Set(raw, "WorldgenEvidenceHead", 17UL); Set(raw, "Dimension", 5U); Set(raw, "DisclosedAxisMask", (ushort)0x1f);
        Set(raw, "DimensionCue", Cue(cueType, 1, 1, 1, 1));
        for (int index = 0; index < 5; ++index)
        {
            object axis = Activator.CreateInstance(axisType)!;
            Set(axis, "AxisIndex", (byte)index); Set(axis, "Role", index == 4 ? (byte)2 : (byte)1);
            Set(axis, "HiddenIn3dProjection", index == 4 ? (byte)1 : (byte)0); Set(axis, "Coordinate", (long)index);
            Set(axis, "Cue", Cue(cueType, index == 4 ? (ushort)2 : (ushort)0, index == 4 ? (ushort)2 : (ushort)0,
                index == 4 ? (ushort)2 : (ushort)0, index == 4 ? (ushort)2 : (ushort)0));
            Set(raw, $"Axis{index}", axis);
        }
        for (int index = 0; index < 2; ++index)
        {
            object route = Activator.CreateInstance(routeType)!;
            Set(route, "Ready", 1U); Set(route, "RequiredHiddenAxis", 4U); Set(route, "RouteId", 100UL + (ulong)index);
            Set(route, "AuthorityHead", 200UL + (ulong)index); Set(route, "StartNodeId", 300UL + (ulong)index);
            Set(route, "ObjectiveNodeId", 400UL + (ulong)index); Set(route, "EnergyCost", 500UL + (ulong)index);
            Set(route, "TransitTicks", 600UL + (ulong)index); Set(route, "CooldownTicks", 700UL + (ulong)index);
            Set(route, "MaximumRiskBasisPoints", 11U + (uint)(11 * index)); Set(route, "OrdinarySteps", (ushort)1); Set(route, "AddedAxisSteps", (ushort)1);
            Set(route, "Cue", Cue(cueType, index == 0 ? (ushort)5 : (ushort)4, index == 0 ? (ushort)5 : (ushort)4,
                index == 0 ? (ushort)5 : (ushort)4, index == 0 ? (ushort)5 : (ushort)4));
            Set(raw, $"Route{index}", route);
        }
        object transit = Activator.CreateInstance(transitType)!;
        Set(transit, "Phase", 1U); Set(transit, "InTransit", 0U); Set(transit, "SelectedRouteId", 100UL);
        Set(transit, "NextRouteStep", 0U); Set(transit, "NodeId", 900UL); Set(transit, "Energy", 901UL); Set(transit, "Cue", Cue(cueType, 5, 5, 5, 5));
        Set(raw, "Transit", transit);
        object seam = Activator.CreateInstance(seamType)!;
        Set(seam, "Ready", 1U); Set(seam, "DestinationDimension", 5U); Set(seam, "RouteId", 100UL); Set(seam, "AuthorityHead", 200UL);
        Set(seam, "SeamId", 1000UL); Set(seam, "DepartureTick", 11UL); Set(seam, "ArrivalTick", 12UL); Set(seam, "ExpiresAtTick", 13UL);
        Set(seam, "RemainingEnergy", 14UL);
        for (int index = 0; index < 5; index++) Set(seam, $"DestinationAxis{index}", (long)(index + 1));
        Set(seam, "Cue", Cue(cueType, 6, 6, 6, 6));
        Set(raw, "SeamArrival", seam);
        return raw;
    }

    private static object BadTop(Assembly assembly, Type rawType, string name, object value)
    { object raw = SampleRaw(assembly, rawType); Set(raw, name, value); return raw; }

    private static object Cue(Assembly assembly, ushort text, ushort shape, ushort tone, ushort haptic) =>
        Cue(assembly.GetType("Latticewake.Game.Interop.NativeD5AccessibleCueV1", true)!, text, shape, tone, haptic);
    private static object Cue(Type cueType, ushort text, ushort shape, ushort tone, ushort haptic)
    { object cue = Activator.CreateInstance(cueType)!; Set(cue, "Text", text); Set(cue, "Shape", shape); Set(cue, "Tone", tone); Set(cue, "Haptic", haptic); return cue; }

    private static void MutateNested(object raw, string fieldName, string nestedField, object value)
    { object nested = Get(raw, fieldName) ?? throw new InvalidOperationException("missing native field"); Set(nested, nestedField, value); Set(raw, fieldName, nested); }
    private static void SetNested(object raw, string field, string nestedField, object value)
    { object nested = Get(raw, field) ?? throw new InvalidOperationException("missing native field"); Set(nested, nestedField, value); Set(raw, field, nested); }
    private static object? Get(object value, string name) => value.GetType().GetField(name, BindingFlags.Instance | BindingFlags.NonPublic)?.GetValue(value);
    private static void Set(object value, string name, object fieldValue)
    { (value.GetType().GetField(name, BindingFlags.Instance | BindingFlags.NonPublic) ?? throw new InvalidOperationException($"{name} is absent.")).SetValue(value, fieldValue); }

    private static void ExpectRejected(MethodInfo convert, object raw, string message)
    {
        try { convert.Invoke(null, new[] { raw }); }
        catch (TargetInvocationException error) when (error.InnerException is InvalidOperationException) { return; }
        throw new InvalidOperationException(message);
    }
    private static void ExpectRejectedCopyInto(MethodInfo convert, object raw, D5SemanticProjectionV1 target, string message)
    {
        try { convert.Invoke(null, new[] { raw, target }); }
        catch (TargetInvocationException error) when (error.InnerException is InvalidOperationException) { return; }
        throw new InvalidOperationException(message);
    }
    private static void Expect(bool condition, string message)
    { if (!condition) throw new InvalidOperationException(message); }
}
