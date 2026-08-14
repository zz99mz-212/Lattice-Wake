namespace Latticewake.Game.Scene3D;

/// <summary>
/// One reusable managed upload slot for a negotiated Scene3D frame.  Native
/// pixels are first rendered atomically into its caller-owned ABI buffer; this
/// slot then copies only a successful receipt.  It contains no simulation
/// handle and cannot issue a command.
/// </summary>
public sealed class Scene3dFrameUploadBuffer
{
    private byte[] rgba = Array.Empty<byte>();
    private byte[] nativeOutput = Array.Empty<byte>();
    private int committedByteCount;

    public Scene3dRenderReceipt? SourceReceipt { get; private set; }

    public ulong PresentedRgbaHash { get; private set; }

    /// <summary>Current reusable managed pixel allocation, for diagnostics.</summary>
    public int PixelCapacity => rgba.Length;

    /// <summary>Only the committed frame bytes are exposed to an SDL upload.</summary>
    public ReadOnlyMemory<byte> Pixels => rgba.AsMemory(0, committedByteCount);

    /// <summary>
    /// Caller-owned native output storage. It is deliberately distinct from
    /// <see cref="Pixels"/>: a cancelled, stale, short, or rejected native call
    /// must not overwrite the last presentable frame.
    /// </summary>
    internal Memory<byte> NativeOutput => nativeOutput;

    internal byte[] NativeOutputArray => nativeOutput;

    // The SDL surface is an assembly-local presentation consumer.  It can
    // upload this completed copy, but cannot modify the buffer or access the
    // unpublished native-output side.
    internal byte[] UploadPixels => rgba;

    /// <summary>
    /// Ensures capacity only when a negotiated device layout changes.  Normal
    /// frames neither allocate nor resize this buffer.
    /// </summary>
    public void EnsureCapacity(Scene3dFrameLayout layout)
    {
        layout.Validate();
        int byteCount = checked((int)layout.RequiredRgbaBytes);
        if (rgba.Length < byteCount)
        {
            rgba = GC.AllocateUninitializedArray<byte>(byteCount);
        }

        if (nativeOutput.Length < byteCount)
        {
            nativeOutput = GC.AllocateUninitializedArray<byte>(byteCount);
        }

        // Keep the current committed frame valid while capacity is prepared
        // for the next successful native publication. This is important when
        // a renderer negotiates a different layout but fails or is cancelled
        // before it can return a complete replacement receipt.
    }

    /// <summary>
    /// Grows only the unpublished native-output side for a negotiated retry.
    /// The currently committed frame remains visible until a complete receipt
    /// has passed validation and <see cref="CopyCommittedFrame"/> is called.
    /// </summary>
    internal void EnsureNativeOutputCapacity(uint requiredRgbaBytes)
    {
        int byteCount = checked((int)requiredRgbaBytes);
        if (nativeOutput.Length < byteCount)
        {
            nativeOutput = GC.AllocateUninitializedArray<byte>(byteCount);
        }
    }

    /// <summary>
    /// Publishes a complete caller-owned native copy after the native v5 call
    /// has returned success.  Rejections/cancellation must not call this
    /// method, preserving the previously committed presentation atomically.
    /// </summary>
    public void CopyCommittedFrame(ReadOnlySpan<byte> nativeRgba, Scene3dRenderReceipt receipt)
    {
        receipt.Layout.Validate();
        int byteCount = checked((int)receipt.Layout.RequiredRgbaBytes);
        if (nativeRgba.Length != byteCount)
        {
            throw new ArgumentException("The native Scene3D copy does not match its negotiated receipt.", nameof(nativeRgba));
        }

        if (rgba.Length < byteCount)
        {
            throw new InvalidOperationException("Allocate the negotiated Scene3D upload slot before publishing a frame.");
        }

        nativeRgba.CopyTo(rgba);
        committedByteCount = byteCount;
        SourceReceipt = receipt;
        PresentedRgbaHash = receipt.RgbaHash;
    }
}
