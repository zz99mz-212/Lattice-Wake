using Latticewake.Game.Presentation.D6;

namespace Latticewake.Game.Tests.Presentation.D6;

/// <summary>Focused callable test for the value-only D6 semantic packet consumer.</summary>
public static class D6SemanticPresentationJourneyTests
{
    public static void Run()
    {
        InactiveMalformedAndStaleAreAtomic();
        PreservesAuditedD6Facts();
        RasterAccessibilityAndWarmAllocationContract();
    }

    private static void InactiveMalformedAndStaleAreAtomic()
    {
        var adapter = new D6SemanticPresentationAdapter();
        Expect(adapter.Update(null, D6SemanticPresentationOptions.Default) == D6SemanticPresentationStatus.Inactive && !adapter.Frame.IsActive,
            "D4/D5/not-active input must not manufacture a D6 presentation frame");
        Packet current = Packet.Create(61, 60);
        _ = adapter.Update(current, D6SemanticPresentationOptions.Default);
        Packet malformed = current with { ConsequenceEnforcement = D6ConsequenceEnforcementFlags.None };
        ExpectThrows<InvalidOperationException>(() => adapter.Update(malformed, D6SemanticPresentationOptions.Default),
            "missing traversal-consequence enforcement is rejected");
        Expect(adapter.Frame.SourceGeneration == 61 && adapter.Frame.IsActive,
            "a malformed packet cannot partially replace the published D6 frame");
        Expect(adapter.Update(Packet.Create(60, 59), D6SemanticPresentationOptions.Default) == D6SemanticPresentationStatus.Stale &&
               adapter.Frame.SourceGeneration == 61,
            "a stale packet must retain the last complete D6 view");
        Packet noPending = Packet.Create(71, 70, pending: false);
        Expect(adapter.Update(noPending, D6SemanticPresentationOptions.Default) == D6SemanticPresentationStatus.Presented &&
               adapter.Frame.ConsequenceEnforcement == (D6ConsequenceEnforcementFlags.EnergySpend | D6ConsequenceEnforcementFlags.Cooldown) && adapter.Frame.PendingTransit.TransitId == 0,
            "a non-pending D6 packet retains resource consequences without inventing arrival enforcement");
    }

    private static void PreservesAuditedD6Facts()
    {
        var adapter = new D6SemanticPresentationAdapter();
        Packet packet = Packet.Create(101, 100);
        Expect(adapter.Update(packet, D6SemanticPresentationOptions.Default) == D6SemanticPresentationStatus.Presented,
            "a complete exact D6 packet must publish");
        D6SemanticPresentationFrame frame = adapter.Frame;
        Expect(frame.RuntimeScope == D6RuntimeScope.TraversalConsequences && frame.CurrentEnergy == 800 && frame.CooldownUntilTick == 120 &&
               frame.ConsequenceEnforcement == (D6ConsequenceEnforcementFlags.ArrivalTick | D6ConsequenceEnforcementFlags.EnergySpend | D6ConsequenceEnforcementFlags.Cooldown) &&
               frame.GetAxis(0).Role == 11 && frame.GetAxis(5).Role == 16 && frame.GetAxis(5).Coordinate == 106,
            "six axes retain numeric roles and copied coordinates; the UI is the only source of x1-x6 labels");
        Expect(frame.GetAxis(5).Cue == new D6SemanticCueIdentity(6, 6, 16, 26, 36),
            "axis cues retain exact Text/Shape/Pattern/Audio/Haptic identities");
        D6RoutePresentationSlot selected = frame.GetRoute(0);
        Expect(selected.Selected && selected.RequiredAxisMask == 0b11_0000 && selected.TouchedAxisMask == 0b11_0000 &&
               selected.PolicyExpectedEnergyCost == 501 && selected.TransitTicks == 601 && selected.CooldownTicks == 701 &&
               selected.PolicyMaximumRiskBasisPoints == 210,
            "route masks and policy metrics remain copied without a locally invented plane or enforcement claim");
        Expect(frame.CurrentTransition.TransitionId == 1301 && frame.CurrentTransition.AffectedAxisMask == 0b11_0000 &&
               frame.PendingTransit.TransitId == 1401 && frame.PendingTransit.ArrivalTick == 112 && frame.PendingTransit.NextStep == 3 &&
               frame.DimensionCue == new D6SemanticCueIdentity(1, 1, 11, 21, 31) &&
               frame.ProjectionContract.SchemaId == 1501 && frame.ProjectionContract.HiddenAxisMask == 0b11_0000 &&
               frame.ProjectionContract.ViewAxis0 == 0 && frame.ProjectionContract.ViewAxis1 == 1 && frame.ProjectionContract.ViewAxis2 == 2 &&
               frame.ProjectionContract.RequiredRoutePreviews == 2 && frame.ProjectionContract.MaximumSimultaneousChoices == 2 &&
               frame.ProjectionContract.Counterplay == D6ProjectionCounterplay.InspectThenCommit && frame.ProjectionContract.CounterplayWindowTicks == 24 && frame.ProjectionContract.DisclosureFlags == 0x7f,
            "current transition, pending transit, and projection contract facts remain visible exact copies");
    }

    private static void RasterAccessibilityAndWarmAllocationContract()
    {
        Packet packet = Packet.Create(161, 160);
        var adapter = new D6SemanticPresentationAdapter();
        var rasterizer = new D6SemanticFrameRasterizer();
        _ = adapter.Update(packet, new D6SemanticPresentationOptions(true, false, false));
        D6SemanticRgbaFrame high = rasterizer.Rasterize(adapter.Frame);
        Expect(high.IsComplete && high.Rgba.Length == D6SemanticRgbaFrame.RgbaBytes && high.RgbaHash == Hash(high.Rgba.Span) &&
               high.DimensionCue == new D6SemanticCueIdentity(1, 1, 11, 21, 31) && high.GetAxisCue(5) == new D6SemanticCueIdentity(6, 6, 16, 26, 36) &&
               high.TransitionCue == new D6SemanticCueIdentity(7, 7, 17, 27, 37) &&
               !typeof(D6SemanticRgbaFrame).GetProperties().Any(property => property.Name is "PendingTransitCue" or "ProjectionCue"),
            "the raster handoff retains copied cue identities and deterministic RGBA bytes without a device claim");
        ReadOnlySpan<byte> pixels = high.Rgba.Span;
        for (int offset = 0; offset < pixels.Length; offset += 4)
            Expect(pixels[offset] == pixels[offset + 1] && pixels[offset] == pixels[offset + 2],
                "high contrast must preserve semantic patterns in grayscale, not colour alone");
        Expect(HashRectangle(pixels, 77, 43, 24, 16) != HashRectangle(pixels, 607, 43, 24, 16),
            "different copied pattern identities produce distinguishable non-colour swatches");

        _ = adapter.Update(packet, new D6SemanticPresentationOptions(false, true, true));
        D6SemanticRgbaFrame first = rasterizer.Rasterize(adapter.Frame);
        ulong hash = first.RgbaHash;
        D6SemanticRgbaFrame second = rasterizer.Rasterize(adapter.Frame);
        Expect(ReferenceEquals(first, second) && hash == second.RgbaHash && second.Options.ReducedFidelity,
            "reduced-motion and low-fidelity output remains a deterministic complete semantic frame");
        _ = adapter.Update(packet, new D6SemanticPresentationOptions(false, true, true));
        long before = GC.GetAllocatedBytesForCurrentThread();
        for (int index = 0; index < 12; index++)
        {
            Expect(adapter.Update(packet, new D6SemanticPresentationOptions(false, true, true)) == D6SemanticPresentationStatus.Presented,
                "a current packet refreshes the fixed presentation storage");
            Expect(ReferenceEquals(second, rasterizer.Rasterize(adapter.Frame)),
                "a warm D6 raster update reuses its exact fixed RGBA buffer");
        }
        Expect(GC.GetAllocatedBytesForCurrentThread() - before == 0,
            "D6 adapter/raster updates must allocate no warm per-frame storage");
    }

    private sealed record Packet(ulong SourceGeneration, ulong Tick, ulong CanonicalHash, ulong CurrentEnergy, ulong CooldownUntilTick, D6RuntimeScope RuntimeScope,
        D6ConsequenceEnforcementFlags ConsequenceEnforcement, D6SemanticCueIdentity DimensionCue, IReadOnlyList<D6AxisSemanticFact> Axes,
        IReadOnlyList<D6RouteSemanticFact> Routes, D6CurrentTransitionSemanticFact CurrentTransition,
        D6PendingTransitSemanticFact PendingTransit, D6ProjectionContractSemanticFact ProjectionContract) : ID6SemanticPacket
    {
        internal static Packet Create(ulong generation, ulong tick, bool pending = true)
        {
            var axes = new D6AxisSemanticFact[6];
            for (byte index = 0; index < axes.Length; index++)
                axes[index] = new(index, (byte)(11 + index), checked((long)(tick + (ulong)index + 1)),
                    new D6SemanticCueIdentity((ushort)(index + 1), (ushort)(index + 1), (ushort)(11 + index), (ushort)(21 + index), (ushort)(31 + index)));
            return new Packet(generation, tick, 901, 800, 120, D6RuntimeScope.TraversalConsequences,
                pending ? D6ConsequenceEnforcementFlags.ArrivalTick | D6ConsequenceEnforcementFlags.EnergySpend | D6ConsequenceEnforcementFlags.Cooldown : D6ConsequenceEnforcementFlags.EnergySpend | D6ConsequenceEnforcementFlags.Cooldown, new(1,1,11,21,31),
                axes, new D6RouteSemanticFact[]
                {
                    new(true, true, 1001, 1101, 0b11_0000, 0b11_0000, 501, 601, 701, 210, new(5,5,15,25,35)),
                    new(true, false, 1002, 1102, 0b10_1000, 0b10_1000, 502, 602, 702, 0, new(4,4,14,24,34)),
                }, new D6CurrentTransitionSemanticFact(1301, 0b11_0000, new(7,7,17,27,37)),
                pending ? new D6PendingTransitSemanticFact(1401, tick + 12, 3) : default,
                new D6ProjectionContractSemanticFact(1, 1501, 0, 1, 2, 1, 1, 1, 0b11_0000, 2, 2,
                    D6ProjectionCounterplay.InspectThenCommit, 24, 0x7f));
        }
    }

    private static ulong Hash(ReadOnlySpan<byte> bytes) { ulong hash = 1469598103934665603UL; foreach (byte value in bytes) { hash ^= value; hash *= 1099511628211UL; } return hash; }
    private static ulong HashRectangle(ReadOnlySpan<byte> pixels, int x, int y, int width, int height)
    { ulong hash=1469598103934665603UL; for(int row=y;row<y+height;row++)for(int column=x;column<x+width;column++){int offset=((row*640)+column)*4;hash^=pixels[offset];hash*=1099511628211UL;hash^=pixels[offset+1];hash*=1099511628211UL;hash^=pixels[offset+2];hash*=1099511628211UL;}return hash; }
    private static void ExpectThrows<T>(Action action, string message) where T : Exception { try { action(); } catch (T) { return; } throw new InvalidOperationException(message); }
    private static void Expect(bool condition, string message) { if (!condition) throw new InvalidOperationException(message); }
}
