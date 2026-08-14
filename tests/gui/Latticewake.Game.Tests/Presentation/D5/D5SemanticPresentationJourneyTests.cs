using Latticewake.Game.Interop;
using Latticewake.Game.Presentation.D5;

namespace Latticewake.Game.Tests.Presentation.D5;

/// <summary>
/// Focused, callable managed journey checks for the D5 semantic overlay
/// adapter. This test creates only public copied-view values; it does not
/// provide a managed simulation, submit an intent, or require a window.
/// Root integration may call <see cref="Run"/> from the shared harness.
/// </summary>
public static class D5SemanticPresentationJourneyTests
{
    public static void Run()
    {
        D4OrNotActiveNeverInventsAD5Frame();
        CopiesFiveAxesTwoRoutesAndConsequences();
        StaleCopiesCannotReplacePublishedFacts();
        AccessibilityOptionsChangeOnlyPresentationSemantics();
        MalformedCopiedViewFailsBeforePublication();
        ReusesItsFixedPresentationStorage();
        RasterizesACompleteSemanticFrame();
        RasterAccessibilityModesRemainTruthfulAndStable();
        RasterizerReusesItsFixedBuffer();
    }

    private static void D4OrNotActiveNeverInventsAD5Frame()
    {
        var adapter = new D5SemanticPresentationAdapter();
        Expect(adapter.Update(null, D5SemanticPresentationOptions.Default) == D5SemanticPresentationStatus.Inactive,
            "the D4/not-active path must be explicit and inert");
        Expect(!adapter.Frame.IsActive,
            "an unavailable D5 copy must not synthesize a fifth-axis frame");
    }

    private static void CopiesFiveAxesTwoRoutesAndConsequences()
    {
        var adapter = new D5SemanticPresentationAdapter();
        D5SemanticProjectionV1 copied = Projection(generation: 41, tick: 40);
        Expect(adapter.Update(copied, D5SemanticPresentationOptions.Default) == D5SemanticPresentationStatus.Presented,
            "a complete copied D5 view must publish");

        D5SemanticPresentationFrame frame = adapter.Frame;
        Expect(frame.IsActive && frame.SourceGeneration == copied.SourceGeneration && frame.Tick == copied.Tick,
            "the frame must identify its exact copied native source");
        Expect(frame.GetAxis(0).Label == "x1" && frame.GetAxis(4).Label == "x5" &&
               frame.GetAxis(4).HiddenIn3dProjection && frame.GetAxis(4).Coordinate == 50,
            "the fixed x1-x5 labels must retain the copied hidden x5 fact");
        Expect(frame.GetAxis(4).Cue == new D5SemanticCueIdentity(2, 2, 2, 2),
            "x5 must retain its text/shape/tone/haptic identity");
        Expect(frame.GetRoute(0).Selected && !frame.GetRoute(1).Selected && frame.GetRoute(1).MaximumRiskBasisPoints == 220 &&
               frame.GetRoute(1).TransitTicks == 602 && frame.GetRoute(1).CooldownTicks == 702,
            "the two bounded route choices must preserve selection, risk, transit, and cooldown facts");
        Expect(frame.Seam.Ready && frame.Seam.DepartureTick == 41 && frame.Seam.ArrivalTick == 44 &&
               frame.Seam.ExpiresAtTick == 48 && frame.GetDestinationAxis(4) == 55,
            "seam timing and all destination coordinates must be copied without a predicted substitute");
        Expect(frame.Transit.Cue == new D5SemanticCueIdentity(5, 5, 5, 5) &&
               frame.Seam.Cue == new D5SemanticCueIdentity(6, 6, 6, 6),
            "route, transit, and seam identities must remain independently addressable");
    }

    private static void StaleCopiesCannotReplacePublishedFacts()
    {
        var adapter = new D5SemanticPresentationAdapter();
        D5SemanticProjectionV1 current = Projection(generation: 81, tick: 80);
        _ = adapter.Update(current, D5SemanticPresentationOptions.Default);
        D5SemanticProjectionV1 stale = Projection(generation: 80, tick: 79);
        Expect(adapter.Update(stale, D5SemanticPresentationOptions.Default) == D5SemanticPresentationStatus.Stale,
            "an older copy must not replace the published D5 frame");
        Expect(adapter.Frame.SourceGeneration == 81 && adapter.Frame.GetAxis(4).Coordinate == 90,
            "a stale copy must leave every prior visible fact intact");

        D5SemanticProjectionV1 conflictingSameGeneration = Projection(generation: 81, tick: 80, campaignHash: 999);
        Expect(adapter.Update(conflictingSameGeneration, D5SemanticPresentationOptions.Default) == D5SemanticPresentationStatus.Stale,
            "a conflicting same-generation copy must fail closed rather than mix native sources");
    }

    private static void AccessibilityOptionsChangeOnlyPresentationSemantics()
    {
        var adapter = new D5SemanticPresentationAdapter();
        D5SemanticProjectionV1 copied = Projection(generation: 121, tick: 120);
        D5SemanticPresentationOptions accessible = new(HighContrast: true, ReducedMotion: true, ReducedFidelity: true);
        _ = adapter.Update(copied, accessible);
        D5SemanticPresentationFrame frame = adapter.Frame;
        Expect(frame.UsesHighContrastPalette && frame.UsesStaticMotionCues && frame.UsesLowFidelityTable,
            "high contrast, reduced motion, and low fidelity must select presentation-only modes");
        Expect(frame.CampaignHash == copied.CampaignHash && frame.D5AuthorityHead == copied.D5AuthorityHead &&
               frame.GetRoute(0).RouteId == copied.Routes[0].RouteId && frame.GetDestinationAxis(4) == copied.SeamArrival.DestinationAxes[4],
            "accessibility modes must not alter copied campaign, route, or seam facts");
    }

    private static void MalformedCopiedViewFailsBeforePublication()
    {
        var adapter = new D5SemanticPresentationAdapter();
        D5SemanticProjectionV1 good = Projection(generation: 161, tick: 160);
        _ = adapter.Update(good, D5SemanticPresentationOptions.Default);
        D5SemanticProjectionV1 malformed = new(good.SourceGeneration, good.CampaignHash, good.D5AuthorityHead, good.Tick,
            good.D4AnchorDigest, good.D4CompletionDigest, good.PolicyDigest, good.WorldgenEvidenceHead, good.DimensionCue,
            good.Axes.Take(4).ToArray(), good.Routes, good.Transit, good.SeamArrival);
        ExpectThrows<InvalidOperationException>(() => adapter.Update(malformed, D5SemanticPresentationOptions.Default),
            "a malformed copied view must fail before it can partially refresh the frame");
        Expect(adapter.Frame.SourceGeneration == good.SourceGeneration && adapter.Frame.IsActive,
            "a malformed copy must leave the previously published complete frame intact");
    }

    private static void ReusesItsFixedPresentationStorage()
    {
        var adapter = new D5SemanticPresentationAdapter();
        D5SemanticProjectionV1 copied = Projection(generation: 201, tick: 200);
        _ = adapter.Update(copied, D5SemanticPresentationOptions.Default); // JIT warm-up.
        D5SemanticPresentationFrame frame = adapter.Frame;
        long before = GC.GetAllocatedBytesForCurrentThread();
        for (int index = 0; index < 32; index++)
        {
            Expect(adapter.Update(copied, D5SemanticPresentationOptions.Default) == D5SemanticPresentationStatus.Presented,
                "a current native copy must refresh the existing semantic frame");
        }
        long allocated = GC.GetAllocatedBytesForCurrentThread() - before;
        Expect(ReferenceEquals(frame, adapter.Frame) && allocated == 0,
            "D5 presentation refresh must reuse its fixed five-axis/two-route storage without per-frame allocation");
    }

    private static void RasterizesACompleteSemanticFrame()
    {
        var adapter = new D5SemanticPresentationAdapter();
        D5SemanticProjectionV1 copied = Projection(generation: 241, tick: 240);
        _ = adapter.Update(copied, D5SemanticPresentationOptions.Default);
        var rasterizer = new D5SemanticFrameRasterizer();
        D5SemanticRgbaFrame frame = rasterizer.Rasterize(adapter.Frame);
        Expect(frame.IsComplete && frame.Rgba.Length == D5SemanticRgbaFrame.RgbaBytes && frame.RgbaHash == Hash(frame.Rgba.Span) &&
               frame.SourceGeneration == copied.SourceGeneration && frame.Tick == copied.Tick,
            "the fixed 640x360 raster must identify a complete copied source and deterministic RGBA payload");
        Expect(frame.DimensionCue == new D5SemanticCueIdentity(1, 1, 1, 1) &&
               frame.GetAxisCue(4) == new D5SemanticCueIdentity(2, 2, 2, 2) &&
               frame.GetRouteCue(1) == new D5SemanticCueIdentity(4, 4, 4, 4) &&
               frame.TransitCue == new D5SemanticCueIdentity(5, 5, 5, 5) &&
               frame.SeamCue == new D5SemanticCueIdentity(6, 6, 6, 6),
            "the raster handoff must retain every future text/shape/tone/haptic identity without claiming a device");
        ReadOnlySpan<byte> pixels = frame.Rgba.Span;
        Expect(HashRectangle(pixels, 84, 44, 30, 18) != HashRectangle(pixels, 588, 44, 30, 18) &&
               HashRectangle(pixels, 268, 158, 32, 20) != HashRectangle(pixels, 590, 254, 32, 20),
            "axis, route, transit, and seam cues must produce distinct non-colour pattern regions");
        ExpectThrows<InvalidOperationException>(() => new D5SemanticFrameRasterizer().Rasterize(new D5SemanticPresentationAdapter().Frame),
            "the rasterizer must reject an inactive D4/not-active frame rather than invent pixels");
    }

    private static void RasterAccessibilityModesRemainTruthfulAndStable()
    {
        var adapter = new D5SemanticPresentationAdapter();
        D5SemanticProjectionV1 copied = Projection(generation: 281, tick: 280);
        var rasterizer = new D5SemanticFrameRasterizer();
        D5SemanticPresentationOptions highContrast = new(true, false, false);
        _ = adapter.Update(copied, highContrast);
        D5SemanticRgbaFrame highContrastFrame = rasterizer.Rasterize(adapter.Frame);
        ReadOnlySpan<byte> contrastPixels = highContrastFrame.Rgba.Span;
        for (int offset = 0; offset < contrastPixels.Length; offset += 4)
        {
            Expect(contrastPixels[offset] == contrastPixels[offset + 1] && contrastPixels[offset] == contrastPixels[offset + 2],
                "high-contrast D5 pixels must preserve semantic patterns in grayscale rather than rely on hue");
        }

        D5SemanticPresentationOptions reducedMotion = new(false, true, false);
        _ = adapter.Update(copied, reducedMotion);
        D5SemanticRgbaFrame first = rasterizer.Rasterize(adapter.Frame);
        ulong firstHash = Hash(first.Rgba.Span);
        D5SemanticRgbaFrame second = rasterizer.Rasterize(adapter.Frame);
        Expect(ReferenceEquals(first, second) && firstHash == Hash(second.Rgba.Span),
            "reduced-motion output must be temporally invariant for identical copied facts");

        D5SemanticPresentationOptions reducedFidelity = new(false, false, true);
        _ = adapter.Update(copied, reducedFidelity);
        D5SemanticRgbaFrame low = rasterizer.Rasterize(adapter.Frame);
        Expect(low.Options.ReducedFidelity && HashRectangle(low.Rgba.Span, 84, 44, 30, 18) != 0 &&
               HashRectangle(low.Rgba.Span, 590, 254, 32, 20) != 0,
            "the low-fidelity table mode must retain axis and seam semantics rather than suppress them");
    }

    private static void RasterizerReusesItsFixedBuffer()
    {
        var adapter = new D5SemanticPresentationAdapter();
        _ = adapter.Update(Projection(generation: 321, tick: 320), D5SemanticPresentationOptions.Default);
        var rasterizer = new D5SemanticFrameRasterizer();
        D5SemanticRgbaFrame frame = rasterizer.Rasterize(adapter.Frame); // JIT warm-up.
        long before = GC.GetAllocatedBytesForCurrentThread();
        for (int index = 0; index < 16; index++)
        {
            Expect(ReferenceEquals(frame, rasterizer.Rasterize(adapter.Frame)),
                "each D5 raster update must reuse its original fixed buffer");
        }
        Expect(GC.GetAllocatedBytesForCurrentThread() - before == 0,
            "a warm D5 raster update must not allocate per frame");
    }

    private static D5SemanticProjectionV1 Projection(ulong generation, ulong tick, ulong campaignHash = 701)
    {
        D5AccessibleCueV1 cue0 = new(0, 0, 0, 0);
        D5AccessibleCueV1 cue1 = new(1, 1, 1, 1);
        D5AccessibleCueV1 cue2 = new(2, 2, 2, 2);
        D5AccessibleCueV1 cue4 = new(4, 4, 4, 4);
        D5AccessibleCueV1 cue5 = new(5, 5, 5, 5);
        D5AccessibleCueV1 cue6 = new(6, 6, 6, 6);
        var axes = new D5AxisDisclosureV1[5];
        for (byte index = 0; index < axes.Length; index++)
        {
            axes[index] = new D5AxisDisclosureV1(index, index == 4 ? (byte)2 : (byte)1, index == 4,
                checked((long)(tick + 10)), index == 4 ? cue2 : cue0);
        }

        return new D5SemanticProjectionV1(generation, campaignHash, 702, tick, 703, 704, 705, 706, cue1, axes,
            new D5RouteDisclosureV1[]
            {
                new(true, 4, 801, 901, 1001, 1101, 501, 601, 701, 110, 2, 1, cue5),
                new(true, 4, 802, 902, 1002, 1102, 502, 602, 702, 220, 3, 1, cue4),
            },
            new D5TransitDisclosureV1(1, false, 801, 0, 1201, 1301, cue5),
            new D5SeamArrivalDisclosureV1(true, 5, 801, 901, 1401, tick + 1, tick + 4, tick + 8, 1402,
                new long[] { 15, 25, 35, 45, 55 }, cue6));
    }

    private static void ExpectThrows<T>(Action action, string message) where T : Exception
    {
        try { action(); }
        catch (T) { return; }
        throw new InvalidOperationException(message);
    }

    private static void Expect(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }

    private static ulong Hash(ReadOnlySpan<byte> bytes)
    {
        ulong hash = 1469598103934665603UL;
        foreach (byte value in bytes) { hash ^= value; hash *= 1099511628211UL; }
        return hash;
    }

    private static ulong HashRectangle(ReadOnlySpan<byte> pixels, int x, int y, int width, int height)
    {
        ulong hash = 1469598103934665603UL;
        for (int row = y; row < y + height; row++)
        {
            for (int column = x; column < x + width; column++)
            {
                int offset = ((row * D5SemanticRgbaFrame.Width) + column) * 4;
                hash ^= pixels[offset]; hash *= 1099511628211UL;
                hash ^= pixels[offset + 1]; hash *= 1099511628211UL;
                hash ^= pixels[offset + 2]; hash *= 1099511628211UL;
            }
        }
        return hash;
    }
}
