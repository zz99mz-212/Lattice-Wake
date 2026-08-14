namespace Latticewake.Game.Rendering;

/// <summary>
/// A signed, selected 3-axis camera frame over the native D4 Safe projection.
/// It is a presentation choice: changing it can change projected pixels but
/// cannot submit a simulation command or change canonical state.
/// </summary>
public readonly record struct D4CameraFrame(
    ulong CameraId,
    ulong CameraRevision,
    byte Axis0,
    byte Axis1,
    byte Axis2,
    sbyte Sign0,
    sbyte Sign1,
    sbyte Sign2)
{
    public static D4CameraFrame Default { get; } = new(1, 1, 0, 1, 2, 1, 1, 1);

    internal void Validate()
    {
        if (CameraId == 0)
        {
            throw new ArgumentOutOfRangeException(nameof(CameraId), "The native D4 render ABI reserves camera id zero.");
        }

        if (Axis0 >= 4 || Axis1 >= 4 || Axis2 >= 4 || Axis0 == Axis1 || Axis0 == Axis2 || Axis1 == Axis2)
        {
            throw new ArgumentOutOfRangeException(nameof(Axis0), "A D4 camera must select three distinct axes in [0, 3].");
        }

        if (!IsSign(Sign0) || !IsSign(Sign1) || !IsSign(Sign2))
        {
            throw new ArgumentOutOfRangeException(nameof(Sign0), "Each D4 camera sign must be -1 or +1.");
        }
    }

    private static bool IsSign(sbyte value) => value is -1 or 1;
}

/// <summary>Facts copied from one native v3 render receipt.</summary>
public sealed record D4RenderReceipt(
    ulong SourceGeneration,
    ulong SimulationTick,
    ulong CanonicalHash,
    ulong ProjectionHash,
    ulong RgbaHash,
    uint Width,
    uint Height,
    uint RowStrideBytes,
    uint SegmentCount,
    uint ActorCount,
    uint PortalPreviewCount,
    uint DrawRecordCount);

/// <summary>
/// Immutable-in-practice managed ownership of one exact native Safe RGBA copy.
/// The underlying byte array is never handed to native code after construction.
/// </summary>
public sealed class D4SafeRgbaFrame
{
    private readonly byte[] rgba;

    internal D4SafeRgbaFrame(byte[] rgba, D4RenderReceipt receipt, D4CameraFrame camera)
    {
        ArgumentNullException.ThrowIfNull(rgba);
        ArgumentNullException.ThrowIfNull(receipt);
        if (rgba.Length != D4SafeRenderContract.RgbaBytes)
        {
            throw new ArgumentException("The D4 Safe frame must retain exactly its negotiated RGBA byte count.", nameof(rgba));
        }

        this.rgba = rgba;
        Receipt = receipt;
        Camera = camera;
    }

    public const int Width = D4SafeRenderContract.Width;
    public const int Height = D4SafeRenderContract.Height;
    public const int RowStrideBytes = D4SafeRenderContract.RowStrideBytes;
    public const int RgbaBytes = D4SafeRenderContract.RgbaBytes;

    public D4RenderReceipt Receipt { get; }

    /// <summary>The signed camera selection used for this presentation copy.</summary>
    public D4CameraFrame Camera { get; }

    /// <summary>Read-only pixels in RGBA row-major order; no canonical state is exposed.</summary>
    public ReadOnlyMemory<byte> Rgba => rgba;
}

/// <summary>Fixed ABI v3 Safe CPU-frame bounds, below the one MiB GUI budget.</summary>
public static class D4SafeRenderContract
{
    public const int Width = 320;
    public const int Height = 180;
    public const int RowStrideBytes = 1280;
    public const int RgbaBytes = 230400;
}
