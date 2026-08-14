namespace Latticewake.Game.Presentation.D6;

/// <summary>Presentation-only accessibility choices; never ABI input or simulation state.</summary>
public readonly record struct D6SemanticPresentationOptions(bool HighContrast, bool ReducedMotion, bool ReducedFidelity)
{
    public static D6SemanticPresentationOptions Default => new(false, false, false);
}

/// <summary>
/// Exact semantic identity copied from the D6 authority. Pattern is separate
/// from Shape; Audio/Haptic are identities for future output adapters only.
/// </summary>
public readonly record struct D6SemanticCueIdentity(ushort Text, ushort Shape, ushort Pattern, ushort Audio, ushort Haptic);

/// <summary>One literal D6 coordinate with the authority's numeric role.</summary>
public readonly record struct D6AxisSemanticFact(byte AxisIndex, byte Role, long Coordinate, D6SemanticCueIdentity Cue);

/// <summary>
/// One route's policy metrics. Axis masks are authoritative copied topology
/// facts; this layer never expands them into edges or coordinates.
/// </summary>
public readonly record struct D6RouteSemanticFact(bool Ready, bool Selected, ulong RouteId, ulong AuthorityHead,
    ulong RequiredAxisMask, ulong TouchedAxisMask, ulong PolicyExpectedEnergyCost, ulong TransitTicks,
    ulong CooldownTicks, uint PolicyMaximumRiskBasisPoints, D6SemanticCueIdentity Cue)
{
    public byte FoldCount { get; init; }
    public byte AddedAxisSteps { get; init; }
    public byte DistinctCutsetCount { get; init; }
    public ulong PolicyDigest { get; init; }
    public ulong ProjectionSchemaId { get; init; }
    public ulong ExpiresAtTick { get; init; }
}

/// <summary>Current transition identity and the axes it affects; zero means no copied current transition.</summary>
public readonly record struct D6CurrentTransitionSemanticFact(ulong TransitionId, ulong AffectedAxisMask,
    D6SemanticCueIdentity Cue)
{
    public ulong RouteId { get; init; }
    public ulong AuthorityHead { get; init; }
    public ulong FromNodeId { get; init; }
    public ulong ToNodeId { get; init; }
    public ulong PolicyExpectedEnergyCost { get; init; }
    public ulong PolicyExpectedArrivalTick { get; init; }
    public ulong PolicyExpectedCooldownTicks { get; init; }
    public uint PolicyExpectedRiskBasisPoints { get; init; }
}

/// <summary>Pending canonical transit timing; zero id means no copied pending transit.</summary>
public readonly record struct D6PendingTransitSemanticFact(ulong TransitId, ulong ArrivalTick, byte NextStep);

/// <summary>The native projection counterplay rule is a copied contract fact, not a local command mode.</summary>
public enum D6ProjectionCounterplay : byte { InspectThenCommit = 1 }

/// <summary>
/// Exact copied fields from <c>arena_d6_projection_contract_v1</c>. They are
/// constraints and disclosures only; none authorizes a local camera or route.
/// </summary>
public readonly record struct D6ProjectionContractSemanticFact(uint SourceVersion, ulong SchemaId,
    byte ViewAxis0, byte ViewAxis1, byte ViewAxis2, sbyte ViewSign0, sbyte ViewSign1, sbyte ViewSign2,
    ushort HiddenAxisMask, byte RequiredRoutePreviews, byte MaximumSimultaneousChoices,
    D6ProjectionCounterplay Counterplay, ulong CounterplayWindowTicks, ulong DisclosureFlags);

/// <summary>D6 enforces traversal resources while leaving combat/threat unresolved.</summary>
public enum D6RuntimeScope : byte { TopologyOnly = 1, TraversalConsequences = 2 }

/// <summary>
/// Copied consequence enforcement flags. Damage, combat, and threat-risk
/// resolution remain explicitly outside this contract.
/// </summary>
[Flags]
public enum D6ConsequenceEnforcementFlags : ulong
{
    None = 0, ArrivalTick = 1, EnergySpend = 2, Cooldown = 4
}

/// <summary>
/// Value-only contract for a future versioned native D6 copy. The interface
/// contains no handle, command, mutable universe collection, or fallback.
/// </summary>
public interface ID6SemanticPacket
{
    ulong SourceGeneration { get; }
    ulong Tick { get; }
    ulong CanonicalHash { get; }
    ulong CurrentEnergy { get; }
    ulong CooldownUntilTick { get; }
    D6RuntimeScope RuntimeScope { get; }
    D6ConsequenceEnforcementFlags ConsequenceEnforcement { get; }
    D6SemanticCueIdentity DimensionCue { get; }
    IReadOnlyList<D6AxisSemanticFact> Axes { get; }
    IReadOnlyList<D6RouteSemanticFact> Routes { get; }
    D6CurrentTransitionSemanticFact CurrentTransition { get; }
    D6PendingTransitSemanticFact PendingTransit { get; }
    D6ProjectionContractSemanticFact ProjectionContract { get; }
}

public enum D6SemanticPresentationStatus { Presented, Inactive, Stale }
public readonly record struct D6AxisPresentationSlot(byte AxisIndex, byte Role, long Coordinate, D6SemanticCueIdentity Cue);
public readonly record struct D6RoutePresentationSlot(bool Ready, bool Selected, ulong RouteId, ulong AuthorityHead,
    ulong RequiredAxisMask, ulong TouchedAxisMask, ulong PolicyExpectedEnergyCost, ulong TransitTicks,
    ulong CooldownTicks, uint PolicyMaximumRiskBasisPoints, D6SemanticCueIdentity Cue)
{
    public byte FoldCount { get; init; }
    public byte AddedAxisSteps { get; init; }
    public byte DistinctCutsetCount { get; init; }
    public ulong PolicyDigest { get; init; }
    public ulong ProjectionSchemaId { get; init; }
    public ulong ExpiresAtTick { get; init; }
}

/// <summary>Fixed six-axis/two-route view buffer holding one complete packet copy.</summary>
public sealed class D6SemanticPresentationFrame
{
    public const int AxisCount = 6, RouteCount = 2;
    private static readonly string[] AxisLabels = { "x1", "x2", "x3", "x4", "x5", "x6" };
    private readonly D6AxisPresentationSlot[] axes = new D6AxisPresentationSlot[AxisCount];
    private readonly D6RoutePresentationSlot[] routes = new D6RoutePresentationSlot[RouteCount];
    internal D6SemanticPresentationFrame() { }
    public bool IsActive { get; private set; }
    public ulong SourceGeneration { get; private set; }
    public ulong Tick { get; private set; }
    public ulong CanonicalHash { get; private set; }
    public ulong CurrentEnergy { get; private set; }
    public ulong CooldownUntilTick { get; private set; }
    public D6RuntimeScope RuntimeScope { get; private set; }
    public D6ConsequenceEnforcementFlags ConsequenceEnforcement { get; private set; }
    public D6SemanticCueIdentity DimensionCue { get; private set; }
    public D6CurrentTransitionSemanticFact CurrentTransition { get; private set; }
    public D6PendingTransitSemanticFact PendingTransit { get; private set; }
    public D6ProjectionContractSemanticFact ProjectionContract { get; private set; }
    public D6SemanticPresentationOptions Options { get; private set; }
    public bool UsesHighContrastPalette => Options.HighContrast;
    public bool UsesStaticMotionCues => Options.ReducedMotion;
    public bool UsesLowFidelityTable => Options.ReducedFidelity;
    public D6AxisPresentationSlot GetAxis(int index) => axes[ValidateIndex(index, AxisCount)];
    public D6RoutePresentationSlot GetRoute(int index) => routes[ValidateIndex(index, RouteCount)];
    public static string AxisLabel(int index) => index is >= 0 and < AxisCount ? AxisLabels[index] : throw new ArgumentOutOfRangeException(nameof(index));

    internal void Publish(ID6SemanticPacket packet, D6SemanticPresentationOptions options)
    {
        IsActive = false;
        SourceGeneration = packet.SourceGeneration; Tick = packet.Tick; CanonicalHash = packet.CanonicalHash;
        CurrentEnergy = packet.CurrentEnergy; CooldownUntilTick = packet.CooldownUntilTick;
        RuntimeScope = packet.RuntimeScope; ConsequenceEnforcement = packet.ConsequenceEnforcement; DimensionCue = packet.DimensionCue;
        CurrentTransition = packet.CurrentTransition; PendingTransit = packet.PendingTransit; ProjectionContract = packet.ProjectionContract;
        Options = options;
        for (int index = 0; index < AxisCount; index++) { D6AxisSemanticFact item = packet.Axes[index]; axes[index] = new(item.AxisIndex, item.Role, item.Coordinate, item.Cue); }
        for (int index = 0; index < RouteCount; index++) { D6RouteSemanticFact item = packet.Routes[index]; routes[index] = new(item.Ready, item.Selected, item.RouteId, item.AuthorityHead, item.RequiredAxisMask, item.TouchedAxisMask, item.PolicyExpectedEnergyCost, item.TransitTicks, item.CooldownTicks, item.PolicyMaximumRiskBasisPoints, item.Cue) { FoldCount=item.FoldCount, AddedAxisSteps=item.AddedAxisSteps, DistinctCutsetCount=item.DistinctCutsetCount, PolicyDigest=item.PolicyDigest, ProjectionSchemaId=item.ProjectionSchemaId, ExpiresAtTick=item.ExpiresAtTick }; }
        IsActive = true;
    }
    internal void Deactivate() => IsActive = false;
    private static int ValidateIndex(int index, int count) { if ((uint)index >= (uint)count) throw new ArgumentOutOfRangeException(nameof(index)); return index; }
}

/// <summary>Fail-closed packet adapter. A reusable staging packet makes publication atomic.</summary>
public sealed class D6SemanticPresentationAdapter
{
    private const ulong AxisMask = (1UL << D6SemanticPresentationFrame.AxisCount) - 1;
    private readonly D6SemanticPresentationFrame frame = new();
    private readonly CapturedPacket captured = new();
    private bool hasPublished; private ulong generation, tick, hash;
    public D6SemanticPresentationFrame Frame => frame;
    public D6SemanticPresentationStatus Update(ID6SemanticPacket? packet, D6SemanticPresentationOptions options)
    {
        if (packet is null) { frame.Deactivate(); return D6SemanticPresentationStatus.Inactive; }
        ValidateShape(packet); captured.CopyFrom(packet); Validate(captured);
        if (hasPublished && (captured.SourceGeneration < generation || (captured.SourceGeneration == generation && (captured.Tick != tick || captured.CanonicalHash != hash)))) return D6SemanticPresentationStatus.Stale;
        frame.Publish(captured, options); hasPublished = true; generation = captured.SourceGeneration; tick = captured.Tick; hash = captured.CanonicalHash;
        return D6SemanticPresentationStatus.Presented;
    }
    private static void ValidateShape(ID6SemanticPacket packet)
    { if (packet.Axes is null || packet.Routes is null || packet.Axes.Count != D6SemanticPresentationFrame.AxisCount || packet.Routes.Count != D6SemanticPresentationFrame.RouteCount) throw new InvalidOperationException("D6 presentation requires a complete copied six-axis/two-route packet."); }
    private static void Validate(ID6SemanticPacket p)
    {
        if (p.Tick == ulong.MaxValue || p.SourceGeneration != p.Tick + 1 || p.CanonicalHash == 0 || p.RuntimeScope != D6RuntimeScope.TraversalConsequences) throw new InvalidOperationException("D6 semantic scope or source stamp was malformed.");
        for (int index=0; index<D6SemanticPresentationFrame.AxisCount; index++) if (p.Axes[index].AxisIndex != index) throw new InvalidOperationException("D6 axes must retain literal x1-x6 order.");
        int selected = 0;
        for (int index=0; index<D6SemanticPresentationFrame.RouteCount; index++)
        {
            D6RouteSemanticFact route=p.Routes[index];
            if ((route.RequiredAxisMask & ~AxisMask)!=0 || (route.TouchedAxisMask & ~AxisMask)!=0 || (route.Ready && (route.RouteId==0 || route.AuthorityHead==0 || route.PolicyExpectedEnergyCost==0 || route.TransitTicks==0 || route.CooldownTicks==0))) throw new InvalidOperationException("D6 route policy metric or axis-mask disclosure was malformed.");
            if(route.Selected) selected++;
        }
        D6CurrentTransitionSemanticFact transition=p.CurrentTransition;
        if ((transition.AffectedAxisMask & ~AxisMask)!=0 || ((transition.TransitionId==0)!=(transition.AffectedAxisMask==0))) throw new InvalidOperationException("D6 current transition disclosure was malformed.");
        D6PendingTransitSemanticFact pending=p.PendingTransit;
        bool pendingTransit = pending.TransitId != 0;
        if ((!pendingTransit && pending.ArrivalTick!=0) || (pendingTransit && pending.ArrivalTick==0) ||
            (pendingTransit && p.ConsequenceEnforcement != (D6ConsequenceEnforcementFlags.ArrivalTick | D6ConsequenceEnforcementFlags.EnergySpend | D6ConsequenceEnforcementFlags.Cooldown)) ||
            (!pendingTransit && p.ConsequenceEnforcement != (D6ConsequenceEnforcementFlags.EnergySpend | D6ConsequenceEnforcementFlags.Cooldown))) throw new InvalidOperationException("D6 pending transit/consequence disclosure was malformed.");
        D6ProjectionContractSemanticFact projection=p.ProjectionContract;
        if (projection.SourceVersion!=1 || projection.SchemaId==0 || projection.ViewAxis0>=D6SemanticPresentationFrame.AxisCount || projection.ViewAxis1>=D6SemanticPresentationFrame.AxisCount || projection.ViewAxis2>=D6SemanticPresentationFrame.AxisCount || projection.ViewAxis0==projection.ViewAxis1 || projection.ViewAxis0==projection.ViewAxis2 || projection.ViewAxis1==projection.ViewAxis2 || projection.ViewSign0 is not (-1 or 1) || projection.ViewSign1 is not (-1 or 1) || projection.ViewSign2 is not (-1 or 1) || (projection.HiddenAxisMask & ~AxisMask)!=0 || projection.RequiredRoutePreviews!=D6SemanticPresentationFrame.RouteCount || projection.MaximumSimultaneousChoices!=D6SemanticPresentationFrame.RouteCount || projection.Counterplay!=D6ProjectionCounterplay.InspectThenCommit || projection.CounterplayWindowTicks==0 || projection.DisclosureFlags==0 || selected>1) throw new InvalidOperationException("D6 projection/selection disclosure was malformed.");
    }
    private sealed class CapturedPacket : ID6SemanticPacket
    {
        private readonly D6AxisSemanticFact[] axes=new D6AxisSemanticFact[D6SemanticPresentationFrame.AxisCount];
        private readonly D6RouteSemanticFact[] routes=new D6RouteSemanticFact[D6SemanticPresentationFrame.RouteCount];
        public ulong SourceGeneration {get;private set;} public ulong Tick {get;private set;} public ulong CanonicalHash {get;private set;} public ulong CurrentEnergy {get;private set;} public ulong CooldownUntilTick {get;private set;} public D6RuntimeScope RuntimeScope {get;private set;} public D6ConsequenceEnforcementFlags ConsequenceEnforcement {get;private set;} public D6SemanticCueIdentity DimensionCue {get;private set;}
        public IReadOnlyList<D6AxisSemanticFact> Axes=>axes; public IReadOnlyList<D6RouteSemanticFact> Routes=>routes; public D6CurrentTransitionSemanticFact CurrentTransition {get;private set;} public D6PendingTransitSemanticFact PendingTransit {get;private set;} public D6ProjectionContractSemanticFact ProjectionContract {get;private set;}
        internal void CopyFrom(ID6SemanticPacket source) { SourceGeneration=source.SourceGeneration;Tick=source.Tick;CanonicalHash=source.CanonicalHash;CurrentEnergy=source.CurrentEnergy;CooldownUntilTick=source.CooldownUntilTick;RuntimeScope=source.RuntimeScope;ConsequenceEnforcement=source.ConsequenceEnforcement;DimensionCue=source.DimensionCue;for(int i=0;i<axes.Length;i++)axes[i]=source.Axes[i];for(int i=0;i<routes.Length;i++)routes[i]=source.Routes[i];CurrentTransition=source.CurrentTransition;PendingTransit=source.PendingTransit;ProjectionContract=source.ProjectionContract; }
    }
}

/// <summary>Reusable managed semantic raster frame. It is not a native renderer receipt or device result.</summary>
public sealed class D6SemanticRgbaFrame
{
    public const int Width=640,Height=360,RowStrideBytes=Width*4,RgbaBytes=RowStrideBytes*Height;
    private readonly byte[] rgba=new byte[RgbaBytes]; private readonly D6SemanticCueIdentity[] axisCues=new D6SemanticCueIdentity[D6SemanticPresentationFrame.AxisCount]; private readonly D6SemanticCueIdentity[] routeCues=new D6SemanticCueIdentity[D6SemanticPresentationFrame.RouteCount];
    internal D6SemanticRgbaFrame() { }
    public ReadOnlyMemory<byte> Rgba=>rgba; internal byte[] UploadPixels=>rgba; public bool IsComplete{get;private set;} public ulong SourceGeneration{get;private set;} public ulong Tick{get;private set;} public ulong CanonicalHash{get;private set;} public ulong RgbaHash{get;private set;} public D6SemanticPresentationOptions Options{get;private set;} public D6SemanticCueIdentity DimensionCue{get;private set;} public D6SemanticCueIdentity TransitionCue{get;private set;}
    public D6SemanticCueIdentity GetAxisCue(int index)=>axisCues[ValidateIndex(index,axisCues.Length)]; public D6SemanticCueIdentity GetRouteCue(int index)=>routeCues[ValidateIndex(index,routeCues.Length)];
    internal Span<byte> Begin(D6SemanticPresentationFrame s) { IsComplete=false;SourceGeneration=s.SourceGeneration;Tick=s.Tick;CanonicalHash=s.CanonicalHash;Options=s.Options;DimensionCue=s.DimensionCue;TransitionCue=s.CurrentTransition.Cue;for(int i=0;i<axisCues.Length;i++)axisCues[i]=s.GetAxis(i).Cue;for(int i=0;i<routeCues.Length;i++)routeCues[i]=s.GetRoute(i).Cue;return rgba; }
    internal void Complete(){ulong h=1469598103934665603UL;foreach(byte v in rgba){h^=v;h*=1099511628211UL;}RgbaHash=h;IsComplete=true;}
    private static int ValidateIndex(int i,int count){if((uint)i>=(uint)count)throw new ArgumentOutOfRangeException(nameof(i));return i;}
}

/// <summary>Deterministic 640x360 D6 semantic overlay, with no clock or animated state.</summary>
public sealed class D6SemanticFrameRasterizer
{
    private readonly D6SemanticRgbaFrame output=new(); public D6SemanticRgbaFrame Frame=>output;
    public D6SemanticRgbaFrame Rasterize(D6SemanticPresentationFrame source)
    {
        ArgumentNullException.ThrowIfNull(source);if(!source.IsActive)throw new InvalidOperationException("An inactive D6 frame cannot be rasterized.");Span<byte> p=output.Begin(source);Palette c=Palette.For(source.Options.HighContrast);Fill(p,0,0,640,360,c.Background);Fill(p,0,0,640,28,c.Header);Text(p,10,7,"D6 TRAVERSAL",2,c.HeaderText);Text(p,190,7,"ENERGY",1,c.HeaderText);Unsigned(p,232,7,source.CurrentEnergy,1,c.HeaderText);Text(p,330,7,"COOLDOWN",1,c.HeaderText);Unsigned(p,382,7,source.CooldownUntilTick,1,c.HeaderText);Swatch(p,600,5,30,18,source.DimensionCue,c,source.Options.ReducedFidelity);
        for(int i=0;i<D6SemanticPresentationFrame.AxisCount;i++){int x=7+i*106;D6AxisPresentationSlot a=source.GetAxis(i);Panel(p,x,38,100,88,c);Text(p,x+6,45,D6SemanticPresentationFrame.AxisLabel(i),2,c.Text);Swatch(p,x+70,43,24,16,a.Cue,c,source.Options.ReducedFidelity);Text(p,x+6,70,"ROLE",1,c.Muted);Unsigned(p,x+32,70,a.Role,1,c.Text);Signed(p,x+6,88,a.Coordinate,1,c.Text);CueText(p,x+6,106,a.Cue,c,source.Options.ReducedFidelity);}
        for(int i=0;i<D6SemanticPresentationFrame.RouteCount;i++){int x=i==0?8:330;D6RoutePresentationSlot r=source.GetRoute(i);Panel(p,x,136,302,82,c);Text(p,x+8,144,i==0?"ROUTE 1":"ROUTE 2",2,r.Selected?c.Emphasis:c.Text);Swatch(p,x+262,142,30,18,r.Cue,c,source.Options.ReducedFidelity);Text(p,x+8,162,r.Selected?"SELECTED":r.Ready?"READY":"CLOSED",1,r.Selected?c.Emphasis:c.Muted);if(r.RouteId!=0){Text(p,x+62,162,"ID",1,c.Muted);Unsigned(p,x+76,162,r.RouteId,1,c.Text);}Text(p,x+8,172,"REQ",1,c.Muted);Mask(p,x+30,172,r.RequiredAxisMask,c.Text);Text(p,x+98,172,"TOUCH",1,c.Muted);Mask(p,x+134,172,r.TouchedAxisMask,c.Text);Text(p,x+8,192,"POL E",1,c.Muted);Unsigned(p,x+32,192,r.PolicyExpectedEnergyCost,1,c.Text);Text(p,x+78,192,"POL R",1,c.Muted);Unsigned(p,x+110,192,r.PolicyMaximumRiskBasisPoints,1,c.Text);Text(p,x+157,192,"T",1,c.Muted);Unsigned(p,x+166,192,r.TransitTicks,1,c.Text);Text(p,x+214,192,"C",1,c.Muted);Unsigned(p,x+223,192,r.CooldownTicks,1,c.Text);CueText(p,x+8,204,r.Cue,c,source.Options.ReducedFidelity);}
        D6CurrentTransitionSemanticFact t=source.CurrentTransition;Panel(p,8,230,198,122,c);Text(p,16,238,"CURRENT TRANSITION",1,c.Text);Swatch(p,166,236,30,18,t.Cue,c,source.Options.ReducedFidelity);Text(p,16,262,t.TransitionId==0?"NONE":"ID",1,c.Muted);if(t.TransitionId!=0)Unsigned(p,34,262,t.TransitionId,1,c.Text);Text(p,16,282,"AFFECT",1,c.Muted);Mask(p,52,282,t.AffectedAxisMask,c.Text);Text(p,16,302,"AXES",1,c.Muted);Plane(p,52,302,t.AffectedAxisMask,c.Text);CueText(p,16,328,t.Cue,c,source.Options.ReducedFidelity);
        D6PendingTransitSemanticFact q=source.PendingTransit;Panel(p,216,230,198,122,c);Text(p,224,238,"PENDING TRANSIT",1,c.Text);Text(p,224,262,q.TransitId==0?"NONE":"ID",1,c.Muted);if(q.TransitId!=0)Unsigned(p,242,262,q.TransitId,1,c.Text);Text(p,224,282,"ARRIVAL",1,c.Muted);Unsigned(p,266,282,q.ArrivalTick,1,c.Text);Text(p,224,302,"NEXT",1,c.Muted);Unsigned(p,254,302,q.NextStep,1,c.Text);Text(p,224,320,q.TransitId==0?"ENERGY AND COOLDOWN ENFORCED":"ENERGY COOLDOWN ARRIVAL ENFORCED",1,c.Emphasis);
        D6ProjectionContractSemanticFact v=source.ProjectionContract;Panel(p,424,230,208,122,c);Text(p,432,238,"PROJECTION CONTRACT",1,c.Text);Text(p,432,252,"SCHEMA",1,c.Muted);Unsigned(p,474,252,v.SchemaId,1,c.Text);Text(p,432,266,"VIEW",1,c.Muted);Text(p,458,266,D6SemanticPresentationFrame.AxisLabel(v.ViewAxis0),1,c.Text);Text(p,474,266,D6SemanticPresentationFrame.AxisLabel(v.ViewAxis1),1,c.Text);Text(p,490,266,D6SemanticPresentationFrame.AxisLabel(v.ViewAxis2),1,c.Text);Text(p,510,266,"SIG",1,c.Muted);Signed(p,530,266,v.ViewSign0,1,c.Text);Signed(p,545,266,v.ViewSign1,1,c.Text);Signed(p,560,266,v.ViewSign2,1,c.Text);Text(p,432,280,"HID",1,c.Muted);Mask(p,454,280,v.HiddenAxisMask,c.Text);Text(p,500,280,"ROU",1,c.Muted);Unsigned(p,522,280,v.RequiredRoutePreviews,1,c.Text);Text(p,540,280,"CHO",1,c.Muted);Unsigned(p,562,280,v.MaximumSimultaneousChoices,1,c.Text);Text(p,432,296,"COUNT",1,c.Muted);Unsigned(p,462,296,(byte)v.Counterplay,1,c.Text);Text(p,480,296,"WIN",1,c.Muted);Unsigned(p,500,296,v.CounterplayWindowTicks,1,c.Text);Text(p,432,312,"DISC",1,c.Muted);Unsigned(p,458,312,v.DisclosureFlags,1,c.Text);Text(p,432,328,"SOURCE VERSION",1,c.Muted);Unsigned(p,510,328,v.SourceVersion,1,c.Text);
        output.Complete();return output;
    }
    private static void Mask(Span<byte> p,int x,int y,ulong m,Color c){if(PopCount(m)==2){Plane(p,x,y,m,c);return;}Unsigned(p,x,y,m,1,c);} private static void Plane(Span<byte> p,int x,int y,ulong m,Color c){if(PopCount(m)!=2){Text(p,x,y,"MASK",1,c);return;}int at=x;for(int i=0;i<6;i++)if((m&(1UL<<i))!=0){Text(p,at,y,D6SemanticPresentationFrame.AxisLabel(i),1,c);at+=15;}}
    private static int PopCount(ulong v){int n=0;while(v!=0){v&=v-1;n++;}return n;}
    private static void Panel(Span<byte>p,int x,int y,int w,int h,Palette c){Fill(p,x,y,w,h,c.Panel);Stroke(p,x,y,w,h,c.Border);} private static void Swatch(Span<byte>p,int x,int y,int w,int h,D6SemanticCueIdentity cue,Palette c,bool low){Fill(p,x,y,w,h,c.Swatch);int stride=low?5:3,k=cue.Pattern%6;for(int yy=1;yy<h-1;yy++)for(int xx=1;xx<w-1;xx++)if(k switch{0=>xx%stride==0,1=>yy%stride==0,2=>(xx+yy)%(stride*2)<stride,3=>(xx-yy+w)%(stride*2)<stride,4=>xx%(stride*2)==0||yy%(stride*2)==0,_=>(xx+yy)%(stride*2)==0})Put(p,x+xx,y+yy,c.Pattern);Stroke(p,x,y,w,h,c.Border);} private static void CueText(Span<byte>p,int x,int y,D6SemanticCueIdentity q,Palette c,bool low){Text(p,x,y,"T",1,c.Muted);Unsigned(p,x+6,y,q.Text,1,c.Text);if(low)return;Text(p,x+20,y,"S",1,c.Muted);Unsigned(p,x+26,y,q.Shape,1,c.Text);Text(p,x+40,y,"P",1,c.Muted);Unsigned(p,x+46,y,q.Pattern,1,c.Text);Text(p,x+60,y,"A",1,c.Muted);Unsigned(p,x+66,y,q.Audio,1,c.Text);Text(p,x+80,y,"H",1,c.Muted);Unsigned(p,x+86,y,q.Haptic,1,c.Text);} private static void Signed(Span<byte>p,int x,int y,long v,int s,Color c){if(v<0){Text(p,x,y,"-",s,c);Unsigned(p,x+4*s,y,unchecked((ulong)-(v+1))+1,s,c);}else Unsigned(p,x,y,(ulong)v,s,c);} private static void Unsigned(Span<byte>p,int x,int y,ulong v,int s,Color c){Span<char>z=stackalloc char[20];int n=20;do{z[--n]=(char)('0'+v%10);v/=10;}while(v!=0);Text(p,x,y,z[n..],s,c);} private static void Text(Span<byte>p,int x,int y,ReadOnlySpan<char>s,int scale,Color c){int at=x;foreach(char ch in s){ushort g=Glyph(ch);for(int row=0;row<5;row++)for(int col=0;col<3;col++)if((g&(1<<(row*3+col)))!=0)Fill(p,at+col*scale,y+row*scale,scale,scale,c);at+=4*scale;}} private static ushort Glyph(char ch)=>ch switch{'0'=>0b111101101101111,'1'=>0b010110010010111,'2'=>0b111001111100111,'3'=>0b111001111001111,'4'=>0b101101111001001,'5'=>0b111100111001111,'6'=>0b111100111101111,'7'=>0b111001010010010,'8'=>0b111101111101111,'9'=>0b111101111001111,'A'=>0b010101111101101,'B'=>0b110101110101110,'C'=>0b111100100100111,'D'=>0b110101101101110,'E'=>0b111100110100111,'F'=>0b111100110100100,'G'=>0b111100101101111,'H'=>0b101101111101101,'I'=>0b111010010010111,'J'=>0b001001001101111,'K'=>0b101101110101101,'L'=>0b100100100100111,'M'=>0b101111111101101,'N'=>0b101111111111101,'O'=>0b111101101101111,'P'=>0b111101111100100,'Q'=>0b111101101111001,'R'=>0b111101111110101,'S'=>0b111100111001111,'T'=>0b111010010010010,'U'=>0b101101101101111,'V'=>0b101101101101010,'W'=>0b101101111111101,'X'=>0b101101010101101,'Y'=>0b101101010010010,'Z'=>0b111001010100111,' '=>0,'-'=>0b000000111000000,_=>0b010000010000010}; private static void Fill(Span<byte>p,int x,int y,int w,int h,Color c){int l=Math.Clamp(x,0,640),t=Math.Clamp(y,0,360),r=Math.Clamp(x+w,0,640),b=Math.Clamp(y+h,0,360);for(int yy=t;yy<b;yy++)for(int xx=l;xx<r;xx++)Put(p,xx,yy,c);}private static void Stroke(Span<byte>p,int x,int y,int w,int h,Color c){Fill(p,x,y,w,1,c);Fill(p,x,y+h-1,w,1,c);Fill(p,x,y,1,h,c);Fill(p,x+w-1,y,1,h,c);}private static void Put(Span<byte>p,int x,int y,Color c){if((uint)x>=640||(uint)y>=360)return;int o=(y*640+x)*4;p[o]=c.R;p[o+1]=c.G;p[o+2]=c.B;p[o+3]=255;}private readonly record struct Color(byte R,byte G,byte B);private readonly record struct Palette(Color Background,Color Header,Color HeaderText,Color Panel,Color Border,Color Text,Color Muted,Color Emphasis,Color Swatch,Color Pattern){internal static Palette For(bool high)=>high?new(new(0,0,0),new(255,255,255),new(0,0,0),new(15,15,15),new(255,255,255),new(255,255,255),new(190,190,190),new(255,255,255),new(35,35,35),new(255,255,255)):new(new(8,13,25),new(26,47,76),new(240,248,255),new(16,29,47),new(116,178,220),new(237,245,255),new(174,203,228),new(255,222,119),new(7,18,32),new(119,220,206));}}
