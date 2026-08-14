namespace Latticewake.Game.Presentation.D5;

/// <summary>
/// Fixed-size CPU RGBA result for the D5 semantic overlay. It is a managed
/// presentation artifact, not a native frame receipt and not device evidence.
/// Cue identities remain available for a future audio/haptic output adapter.
/// </summary>
public sealed class D5SemanticRgbaFrame
{
    public const int Width = 640;
    public const int Height = 360;
    public const int RowStrideBytes = Width * 4;
    public const int RgbaBytes = RowStrideBytes * Height;

    private readonly byte[] rgba = new byte[RgbaBytes];
    private readonly D5SemanticCueIdentity[] axisCues = new D5SemanticCueIdentity[D5SemanticPresentationFrame.AxisCount];
    private readonly D5SemanticCueIdentity[] routeCues = new D5SemanticCueIdentity[D5SemanticPresentationFrame.RouteCount];

    internal D5SemanticRgbaFrame() { }

    public ReadOnlyMemory<byte> Rgba => rgba;
    /// <summary>
    /// Internal zero-copy upload ownership for the root SDL integration. The
    /// surface may read it only while presenting this complete frame and must
    /// never retain or mutate it.
    /// </summary>
    internal byte[] UploadPixels => rgba;
    public bool IsComplete { get; private set; }
    public ulong SourceGeneration { get; private set; }
    public ulong CampaignHash { get; private set; }
    public ulong D5AuthorityHead { get; private set; }
    public ulong Tick { get; private set; }
    /// <summary>Deterministic FNV-1a hash of the complete managed RGBA frame.</summary>
    public ulong RgbaHash { get; private set; }
    public D5SemanticPresentationOptions Options { get; private set; }
    public D5SemanticCueIdentity DimensionCue { get; private set; }
    public D5SemanticCueIdentity TransitCue { get; private set; }
    public D5SemanticCueIdentity SeamCue { get; private set; }

    public D5SemanticCueIdentity GetAxisCue(int index) => axisCues[ValidateIndex(index, axisCues.Length)];
    public D5SemanticCueIdentity GetRouteCue(int index) => routeCues[ValidateIndex(index, routeCues.Length)];

    internal Span<byte> Begin(D5SemanticPresentationFrame source)
    {
        IsComplete = false;
        SourceGeneration = source.SourceGeneration;
        CampaignHash = source.CampaignHash;
        D5AuthorityHead = source.D5AuthorityHead;
        Tick = source.Tick;
        Options = source.Options;
        DimensionCue = source.DimensionCue;
        TransitCue = source.Transit.Cue;
        SeamCue = source.Seam.Cue;
        for (int index = 0; index < axisCues.Length; index++) axisCues[index] = source.GetAxis(index).Cue;
        for (int index = 0; index < routeCues.Length; index++) routeCues[index] = source.GetRoute(index).Cue;
        return rgba;
    }

    internal void Complete()
    {
        ulong hash = 1469598103934665603UL;
        foreach (byte value in rgba)
        {
            hash ^= value;
            hash *= 1099511628211UL;
        }
        RgbaHash = hash;
        IsComplete = true;
    }

    private static int ValidateIndex(int index, int count)
    {
        if ((uint)index >= (uint)count) throw new ArgumentOutOfRangeException(nameof(index));
        return index;
    }
}

/// <summary>
/// Draws a truthful, fixed-capacity D5 semantic overlay from copied view facts.
/// It has no clock, animation phase, native handle, device, or command path.
/// Consequently reduced-motion output is temporally invariant for identical
/// copied input and options.
/// </summary>
public sealed class D5SemanticFrameRasterizer
{
    private const int HeaderHeight = 28;
    private readonly D5SemanticRgbaFrame output = new();

    /// <summary>One reusable 640x360 frame; no allocation occurs during a warm raster update.</summary>
    public D5SemanticRgbaFrame Frame => output;

    public D5SemanticRgbaFrame Rasterize(D5SemanticPresentationFrame source)
    {
        ArgumentNullException.ThrowIfNull(source);
        if (!source.IsActive)
        {
            throw new InvalidOperationException("An inactive D5 semantic frame cannot be rasterized.");
        }

        Span<byte> pixels = output.Begin(source);
        Palette palette = Palette.For(source.Options.HighContrast);
        Clear(pixels, palette.Background);
        FillRect(pixels, 0, 0, D5SemanticRgbaFrame.Width, HeaderHeight, palette.Header);
        DrawText(pixels, 12, 7, "D5 SEMANTIC FRAME", 2, palette.HeaderText);
        DrawCueSwatch(pixels, 592, 4, 40, 20, source.DimensionCue, palette, source.Options.ReducedFidelity);

        DrawAxisPanels(pixels, source, palette);
        DrawRoutePanels(pixels, source, palette);
        DrawTransitPanel(pixels, source, palette);
        DrawSeamPanel(pixels, source, palette);

        output.Complete();
        return output;
    }

    private static void DrawAxisPanels(Span<byte> pixels, D5SemanticPresentationFrame source, Palette palette)
    {
        for (int index = 0; index < D5SemanticPresentationFrame.AxisCount; index++)
        {
            int x = 8 + (index * 126);
            D5AxisSemanticSlot axis = source.GetAxis(index);
            DrawPanel(pixels, x, 38, 116, 104, palette);
            DrawText(pixels, x + 8, 46, axis.Label, 2, palette.Text);
            DrawCueSwatch(pixels, x + 76, 44, 30, 18, axis.Cue, palette, source.Options.ReducedFidelity);
            DrawLong(pixels, x + 8, 74, axis.Coordinate, 2, palette.Text);
            DrawText(pixels, x + 8, 104, axis.HiddenIn3dProjection ? "HIDDEN" : "VISIBLE", 1, palette.MutedText);
            DrawCueText(pixels, x + 8, 122, axis.Cue, palette, source.Options.ReducedFidelity);
        }
    }

    private static void DrawRoutePanels(Span<byte> pixels, D5SemanticPresentationFrame source, Palette palette)
    {
        for (int index = 0; index < D5SemanticPresentationFrame.RouteCount; index++)
        {
            int x = index == 0 ? 8 : 330;
            D5RouteSemanticSlot route = source.GetRoute(index);
            DrawPanel(pixels, x, 152, 302, 86, palette);
            DrawText(pixels, x + 8, 160, route.Label, 2, route.Selected ? palette.EmphasisText : palette.Text);
            DrawCueSwatch(pixels, x + 260, 158, 32, 20, route.Cue, palette, source.Options.ReducedFidelity);
            DrawText(pixels, x + 8, 188, route.Ready ? "READY" : "UNREADY", 1, palette.MutedText);
            DrawText(pixels, x + 72, 188, "RISK", 1, palette.MutedText);
            DrawUnsigned(pixels, x + 108, 188, route.MaximumRiskBasisPoints, 1, palette.Text);
            DrawText(pixels, x + 138, 188, "BP", 1, palette.MutedText);
            DrawText(pixels, x + 8, 208, "E", 1, palette.MutedText);
            DrawUnsigned(pixels, x + 20, 208, route.EnergyCost, 1, palette.Text);
            DrawText(pixels, x + 76, 208, "T", 1, palette.MutedText);
            DrawUnsigned(pixels, x + 88, 208, route.TransitTicks, 1, palette.Text);
            DrawText(pixels, x + 144, 208, "C", 1, palette.MutedText);
            DrawUnsigned(pixels, x + 156, 208, route.CooldownTicks, 1, palette.Text);
            DrawCueText(pixels, x + 214, 208, route.Cue, palette, source.Options.ReducedFidelity);
        }
    }

    private static void DrawTransitPanel(Span<byte> pixels, D5SemanticPresentationFrame source, Palette palette)
    {
        D5TransitSemanticState transit = source.Transit;
        DrawPanel(pixels, 8, 248, 302, 104, palette);
        DrawText(pixels, 16, 256, "TRANSIT", 2, palette.Text);
        DrawCueSwatch(pixels, 268, 254, 32, 20, transit.Cue, palette, source.Options.ReducedFidelity);
        DrawText(pixels, 16, 286, transit.InTransit ? "IN TRANSIT" : "AT NODE", 1, palette.MutedText);
        DrawText(pixels, 16, 306, "PHASE", 1, palette.MutedText);
        DrawUnsigned(pixels, 54, 306, transit.Phase, 1, palette.Text);
        DrawText(pixels, 88, 306, "STEP", 1, palette.MutedText);
        DrawUnsigned(pixels, 118, 306, transit.NextRouteStep, 1, palette.Text);
        DrawText(pixels, 16, 326, "ENERGY", 1, palette.MutedText);
        DrawUnsigned(pixels, 58, 326, transit.Energy, 1, palette.Text);
        DrawCueText(pixels, 178, 326, transit.Cue, palette, source.Options.ReducedFidelity);
    }

    private static void DrawSeamPanel(Span<byte> pixels, D5SemanticPresentationFrame source, Palette palette)
    {
        D5SeamSemanticState seam = source.Seam;
        DrawPanel(pixels, 320, 248, 312, 104, palette);
        DrawText(pixels, 328, 256, "SEAM", 2, palette.Text);
        DrawCueSwatch(pixels, 590, 254, 32, 20, seam.Cue, palette, source.Options.ReducedFidelity);
        DrawText(pixels, 328, 286, seam.Ready ? "ARRIVAL READY" : "NO ARRIVAL", 1, palette.MutedText);
        DrawText(pixels, 328, 306, "D", 1, palette.MutedText);
        DrawUnsigned(pixels, 340, 306, seam.DepartureTick, 1, palette.Text);
        DrawText(pixels, 400, 306, "A", 1, palette.MutedText);
        DrawUnsigned(pixels, 412, 306, seam.ArrivalTick, 1, palette.Text);
        DrawText(pixels, 472, 306, "X", 1, palette.MutedText);
        DrawUnsigned(pixels, 484, 306, seam.ExpiresAtTick, 1, palette.Text);
        for (int index = 0; index < D5SemanticPresentationFrame.AxisCount; index++)
        {
            int x = 328 + (index * 59);
            DrawText(pixels, x, 326, "X", 1, palette.MutedText);
            DrawUnsigned(pixels, x + 7, 326, (uint)(index + 1), 1, palette.MutedText);
            DrawLong(pixels, x, 338, source.GetDestinationAxis(index), 1, palette.Text);
        }
    }

    private static void DrawPanel(Span<byte> pixels, int x, int y, int width, int height, Palette palette)
    {
        FillRect(pixels, x, y, width, height, palette.Panel);
        StrokeRect(pixels, x, y, width, height, palette.Border);
    }

    private static void DrawCueSwatch(Span<byte> pixels, int x, int y, int width, int height,
        D5SemanticCueIdentity cue, Palette palette, bool reducedFidelity)
    {
        FillRect(pixels, x, y, width, height, palette.SwatchBackground);
        int pattern = cue.Shape % 7;
        int stride = reducedFidelity ? 5 : 3;
        for (int localY = 1; localY < height - 1; localY++)
        {
            for (int localX = 1; localX < width - 1; localX++)
            {
                bool mark = pattern switch
                {
                    0 => localX % stride == 0,
                    1 => localY % stride == 0,
                    2 => (localX + localY) % (stride * 2) < stride,
                    3 => (localX - localY + width) % (stride * 2) < stride,
                    4 => (localX % (stride * 2) == 0) || (localY % (stride * 2) == 0),
                    5 => (localX + localY) % (stride * 2) == 0,
                    _ => localX == localY || localX == width - localY - 1,
                };
                if (mark) SetPixel(pixels, x + localX, y + localY, palette.Pattern);
            }
        }
        StrokeRect(pixels, x, y, width, height, palette.Border);
    }

    private static void DrawCueText(Span<byte> pixels, int x, int y, D5SemanticCueIdentity cue,
        Palette palette, bool reducedFidelity)
    {
        // Text/shape/tone/haptic identities stay visible even when a future
        // output device is unavailable. The compact format is intentionally
        // stable and not a substitute for generated audio or haptic output.
        DrawText(pixels, x, y, "T", 1, palette.MutedText); DrawUnsigned(pixels, x + 7, y, cue.Text, 1, palette.Text);
        if (reducedFidelity) return;
        DrawText(pixels, x + 21, y, "S", 1, palette.MutedText); DrawUnsigned(pixels, x + 28, y, cue.Shape, 1, palette.Text);
        DrawText(pixels, x + 42, y, "A", 1, palette.MutedText); DrawUnsigned(pixels, x + 49, y, cue.Tone, 1, palette.Text);
        DrawText(pixels, x + 63, y, "H", 1, palette.MutedText); DrawUnsigned(pixels, x + 70, y, cue.Haptic, 1, palette.Text);
    }

    private static void DrawLong(Span<byte> pixels, int x, int y, long value, int scale, Color color)
    {
        if (value < 0)
        {
            DrawText(pixels, x, y, "-", scale, color);
            DrawUnsigned(pixels, x + (4 * scale), y, unchecked((ulong)-(value + 1)) + 1, scale, color);
            return;
        }
        DrawUnsigned(pixels, x, y, (ulong)value, scale, color);
    }

    private static void DrawUnsigned(Span<byte> pixels, int x, int y, ulong value, int scale, Color color)
    {
        Span<char> digits = stackalloc char[20];
        int start = digits.Length;
        do { digits[--start] = (char)('0' + (value % 10)); value /= 10; } while (value != 0);
        DrawText(pixels, x, y, digits[start..], scale, color);
    }

    private static void DrawText(Span<byte> pixels, int x, int y, ReadOnlySpan<char> text, int scale, Color color)
    {
        int cursor = x;
        foreach (char character in text)
        {
            string rows = GlyphRows(character);
            for (int row = 0; row < 7; row++)
            {
                for (int column = 0; column < 5; column++)
                {
                    if (rows[(row * 5) + column] == '1') FillRect(pixels, cursor + (column * scale), y + (row * scale), scale, scale, color);
                }
            }
            cursor += 6 * scale;
        }
    }

    private static string GlyphRows(char character) => character switch
    {
        '0' => "0111010001100111010110011011100" + "0000", '1' => "0010001100001000010000100001110" + "0000",
        '2' => "0111010001000010001000100011111" + "0000", '3' => "1111000001001100000110001011100" + "0000",
        '4' => "0001000110010101001011111000100" + "0000", '5' => "1111110000111100000110001011100" + "0000",
        '6' => "0111010000100001111010001101110" + "0000", '7' => "1111100001000100010001000010000" + "0000",
        '8' => "0111010001100010111010001101110" + "0000", '9' => "0111010001011110000110001011100" + "0000",
        'A' => "0111010001100011111110001100011" + "0000", 'B' => "11110100011000111110100011000111110",
        'C' => "011101000110000100001000101110" + "00000", 'D' => "11110100011000110001100011000111110",
        'E' => "11111100001000011110100001000011111", 'F' => "11111100001000011110100001000010000",
        'H' => "10001100011000111111100011000110001", 'I' => "111110010000100001000010011111" + "00000",
        'K' => "10001100101010011000101001001010001", 'M' => "10001110111010110101100011000110001",
        'N' => "10001110011010110011100011000110001", 'O' => "01110100011000110001100011000101110",
        'P' => "11110100011000111110100001000010000", 'R' => "11110100011000111110101001001010001",
        'S' => "01111100001000001110000011000101110", 'T' => "1111100100001000010000100000100" + "0000",
        'V' => "10001100011000110001100010101000100", 'X' => "10001100010101000100010101000110001",
        'Y' => "1000110001010100010000100000100" + "0000", '-' => "00000000000000001110000000000000000",
        ' ' => "00000000000000000000000000000000000", _ => "00000000000000000000000000000000000",
    };

    private static void Clear(Span<byte> pixels, Color color)
    {
        for (int offset = 0; offset < pixels.Length; offset += 4)
        {
            pixels[offset] = color.Red; pixels[offset + 1] = color.Green; pixels[offset + 2] = color.Blue; pixels[offset + 3] = byte.MaxValue;
        }
    }

    private static void FillRect(Span<byte> pixels, int x, int y, int width, int height, Color color)
    {
        int left = Math.Clamp(x, 0, D5SemanticRgbaFrame.Width);
        int top = Math.Clamp(y, 0, D5SemanticRgbaFrame.Height);
        int right = Math.Clamp(x + width, 0, D5SemanticRgbaFrame.Width);
        int bottom = Math.Clamp(y + height, 0, D5SemanticRgbaFrame.Height);
        for (int row = top; row < bottom; row++)
        {
            for (int column = left; column < right; column++) SetPixel(pixels, column, row, color);
        }
    }

    private static void StrokeRect(Span<byte> pixels, int x, int y, int width, int height, Color color)
    {
        FillRect(pixels, x, y, width, 1, color); FillRect(pixels, x, y + height - 1, width, 1, color);
        FillRect(pixels, x, y, 1, height, color); FillRect(pixels, x + width - 1, y, 1, height, color);
    }

    private static void SetPixel(Span<byte> pixels, int x, int y, Color color)
    {
        if ((uint)x >= D5SemanticRgbaFrame.Width || (uint)y >= D5SemanticRgbaFrame.Height) return;
        int offset = ((y * D5SemanticRgbaFrame.Width) + x) * 4;
        pixels[offset] = color.Red; pixels[offset + 1] = color.Green; pixels[offset + 2] = color.Blue; pixels[offset + 3] = byte.MaxValue;
    }

    private readonly record struct Color(byte Red, byte Green, byte Blue);
    private readonly record struct Palette(Color Background, Color Header, Color HeaderText, Color Panel, Color Border,
        Color Text, Color MutedText, Color EmphasisText, Color SwatchBackground, Color Pattern)
    {
        internal static Palette For(bool highContrast) => highContrast
            ? new Palette(new(0, 0, 0), new(245, 245, 245), new(0, 0, 0), new(16, 16, 16), new(255, 255, 255),
                new(255, 255, 255), new(190, 190, 190), new(255, 255, 255), new(35, 35, 35), new(255, 255, 255))
            : new Palette(new(8, 13, 25), new(21, 46, 76), new(240, 248, 255), new(16, 29, 47), new(116, 178, 220),
                new(237, 245, 255), new(174, 203, 228), new(255, 222, 119), new(7, 18, 32), new(119, 220, 206));
    }
}
