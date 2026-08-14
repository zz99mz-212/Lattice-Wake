namespace Latticewake.Game.Scene3D;

/// <summary>
/// Presentation-only detail preference for the native Scene3D consumer.  It
/// is deliberately a request rather than a simulation rule: the native ABI
/// negotiates the result against the active device's measured budget.
/// </summary>
public enum Scene3dDetailPreference : uint
{
    Full = 0,
    Balanced = 1,
    Performance = 2,
    Accessibility = 3,
}

/// <summary>Comfort-limited camera projection modes implemented by native Scene3D.</summary>
public enum Scene3dCameraProjection : uint
{
    Orthographic = 0,
    Perspective = 1,
}

/// <summary>
/// Fixed, no-roll views.  A free-look controller is intentionally not part of
/// the first bridge because it would make dimensional orientation harder to
/// read without changing any canonical coordinate.
/// </summary>
public enum Scene3dCameraView : uint
{
    ForwardComfort = 0,
    IsometricComfort = 1,
}

/// <summary>
/// Camera facts copied into a native request.  This has no session reference
/// and may not be used to submit commands or mutate canonical state.
/// </summary>
public readonly record struct Scene3dCameraState(
    ulong CameraId,
    ulong CameraRevision,
    Scene3dCameraProjection Projection,
    Scene3dCameraView View,
    ushort FieldOfViewDegrees,
    ushort NearPlaneUnits,
    ushort FarPlaneUnits,
    ushort OrthographicSpanUnits)
{
    public static Scene3dCameraState ComfortDefault { get; } = new(
        CameraId: 1,
        CameraRevision: 1,
        Projection: Scene3dCameraProjection.Perspective,
        View: Scene3dCameraView.ForwardComfort,
        FieldOfViewDegrees: 70,
        NearPlaneUnits: 1,
        FarPlaneUnits: 96,
        OrthographicSpanUnits: 64);

    public void Validate()
    {
        if (CameraId == 0)
        {
            throw new ArgumentOutOfRangeException(nameof(CameraId), "Scene3D reserves camera id zero.");
        }

        if (!Enum.IsDefined(Projection) || !Enum.IsDefined(View))
        {
            throw new ArgumentOutOfRangeException(nameof(Projection), "Unknown Scene3D camera mode.");
        }

        if (FieldOfViewDegrees is < 55 or > 90 ||
            NearPlaneUnits is < 1 or > 8 ||
            FarPlaneUnits is < 16 or > 256 ||
            FarPlaneUnits <= NearPlaneUnits ||
            OrthographicSpanUnits is < 16 or > 96)
        {
            throw new ArgumentOutOfRangeException(nameof(FieldOfViewDegrees),
                "The requested camera is outside the native comfort envelope.");
        }
    }
}

/// <summary>
/// A negotiated output layout.  The row stride and byte count describe one
/// caller-owned native output range; no depth, topology, actor identity, or
/// mutable simulation state is exposed to the managed presentation layer.
/// </summary>
public readonly record struct Scene3dFrameLayout(
    uint Width,
    uint Height,
    uint RowStrideBytes,
    uint RequiredRgbaBytes)
{
    public uint PackedRowBytes => checked(Width * 4U);

    public void Validate()
    {
        if (Width == 0 || Height == 0 || RowStrideBytes < PackedRowBytes)
        {
            throw new ArgumentOutOfRangeException(nameof(Width), "A Scene3D layout requires non-zero RGBA rows.");
        }

        ulong required = ((ulong)(Height - 1U) * RowStrideBytes) + PackedRowBytes;
        if (required > uint.MaxValue || RequiredRgbaBytes != required)
        {
            throw new ArgumentOutOfRangeException(nameof(RequiredRgbaBytes),
                "The Scene3D byte count must cover exactly the final packed pixel row.");
        }
    }
}

/// <summary>
/// Native-advertised device envelope.  Limits are negotiated per active
/// device and presentation path; they are not a product-wide resolution cap.
/// A CPU-only device advertises <see cref="SupportsSpirv"/> as false while
/// preserving the same valid CPU render request path.
/// </summary>
public readonly record struct Scene3dDeviceLimits(
    uint MinimumWidth,
    uint MinimumHeight,
    uint MaximumWidth,
    uint MaximumHeight,
    ulong MaximumRgbaBytes,
    uint SupportedDetailMask,
    uint SupportedCameraMask,
    uint SupportedAccessibilityFlags,
    uint MaximumFramesInFlight,
    bool SupportsSpirv,
    bool SupportsCpuFallback = true)
{
    public void Validate()
    {
        if (MinimumWidth == 0 || MinimumHeight == 0 ||
            MaximumWidth < MinimumWidth || MaximumHeight < MinimumHeight ||
            MaximumRgbaBytes == 0 || MaximumFramesInFlight == 0 || !SupportsCpuFallback)
        {
            throw new ArgumentOutOfRangeException(nameof(MaximumRgbaBytes), "Native Scene3D limits are malformed.");
        }
    }

    public bool Supports(Scene3dDetailPreference preference) =>
        (SupportedDetailMask & (1U << checked((int)preference))) != 0;
}

/// <summary>
/// A window/device request before native negotiation.  Requested dimensions
/// are intentionally arbitrary RGBA dimensions rather than a fixed list of
/// product tiers.  The caller must obtain the final layout and path from the
/// v5 receipt before allocating or presenting a frame.
/// </summary>
public readonly record struct Scene3dRenderRequest(
    uint RequestedWidth,
    uint RequestedHeight,
    Scene3dDetailPreference DetailPreference,
    uint AccessibilityFlags,
    Scene3dCameraState Camera,
    bool CancellationRequested,
    uint RequestedRowStrideBytes = 0,
    ulong PresentationRevision = 1)
{
    /// <summary>
    /// Uses tightly packed RGBA by default, but preserves a caller-selected
    /// stride so a window backend may use its own negotiated upload pitch.
    /// </summary>
    public uint EffectiveRequestedRowStrideBytes => RequestedRowStrideBytes == 0
        ? checked(RequestedWidth * 4U)
        : RequestedRowStrideBytes;

    public void Validate(Scene3dDeviceLimits limits)
    {
        limits.Validate();
        Camera.Validate();
        if (RequestedWidth < limits.MinimumWidth || RequestedHeight < limits.MinimumHeight ||
            RequestedWidth > limits.MaximumWidth || RequestedHeight > limits.MaximumHeight)
        {
            throw new ArgumentOutOfRangeException(nameof(RequestedWidth),
                "The requested Scene3D extent is outside this device's negotiated envelope.");
        }

        if (!limits.Supports(DetailPreference))
        {
            throw new ArgumentOutOfRangeException(nameof(DetailPreference),
                "This native device does not support the requested presentation preference.");
        }

        if ((limits.SupportedCameraMask & (1U << checked((int)Camera.View))) == 0)
        {
            throw new ArgumentOutOfRangeException(nameof(Camera),
                "This native device does not support the requested comfort camera view.");
        }

        if ((AccessibilityFlags & ~limits.SupportedAccessibilityFlags) != 0)
        {
            throw new ArgumentOutOfRangeException(nameof(AccessibilityFlags),
                "The request contains accessibility flags not negotiated by the native presentation route.");
        }

        if (EffectiveRequestedRowStrideBytes < checked(RequestedWidth * 4U))
        {
            throw new ArgumentOutOfRangeException(nameof(RequestedRowStrideBytes),
                "The requested Scene3D row stride cannot truncate an RGBA row.");
        }

        ulong requestedBytes = ((ulong)(RequestedHeight - 1U) * EffectiveRequestedRowStrideBytes) +
            ((ulong)RequestedWidth * 4U);
        if (requestedBytes > limits.MaximumRgbaBytes || requestedBytes > uint.MaxValue)
        {
            throw new ArgumentOutOfRangeException(nameof(RequestedRowStrideBytes),
                "The requested Scene3D output exceeds the native presentation byte budget.");
        }
    }
}

/// <summary>Facts returned by one successful native v5 Scene3D copy.</summary>
public readonly record struct Scene3dRenderReceipt(
    ulong SourceGeneration,
    ulong SimulationTick,
    ulong CanonicalHash,
    ulong ProjectionHash,
    ulong RgbaHash,
    Scene3dFrameLayout Layout,
    Scene3dDetailPreference EffectiveDetail,
    uint EffectiveAccessibilityFlags,
    uint SegmentCount,
    uint ActorCount,
    uint CueCount,
    uint PortalPreviewCount,
    bool ReducedFidelity,
    bool SpirvDispatched)
{
    /// <summary>
    /// Explicit presentation-path indicator for HUD/accessibility messaging.
    /// It is derived from the native receipt and never selects a simulation
    /// path or changes the requested canonical state.
    /// </summary>
    public bool IsCpuFallback => !SpirvDispatched;
}
