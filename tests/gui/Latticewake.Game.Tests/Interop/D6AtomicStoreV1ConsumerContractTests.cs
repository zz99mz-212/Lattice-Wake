using System.Reflection;
using Latticewake.Game.Interop;

namespace Latticewake.Game.Tests.Interop;

/// <summary>Focused managed D6 durability checks; root registers the shared-host test.</summary>
public static class D6AtomicStoreV1ConsumerContractTests
{
    public static void Run()
    {
        D6AtomicStoreCapabilitiesV1 caps = NativeD6AtomicStoreSession.GetCapabilities();
        Expect(caps.MaximumArtifactBytes == 14_745_856 &&
               (caps.FeatureFlags & 0x000fUL) == 0x000fUL,
            "managed D6 durability must pin the full product-validated LWD6 envelope");

        ExpectThrows<ArgumentException>(() => NativeD6AtomicStoreSession.Open("relative"),
            "relative save roots must reject before native open");
        Type journey = typeof(NativeD6AtomicStoreSession).Assembly.GetType(
            "Latticewake.Game.App.D6DurableSaveJourneyV1", throwOnError: true)!;
        MethodInfo storeDirectory = journey.GetMethod("StoreDirectory",
            BindingFlags.Static | BindingFlags.NonPublic) ??
            throw new InvalidOperationException("D6 durable journey lacks its isolated slot selector.");
        Expect(storeDirectory.ReturnType == typeof(string),
            "D6 durable slot selection must remain an opaque path composition");
    }

    private static void Expect(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }
    private static void ExpectThrows<T>(Action action, string message) where T : Exception
    {
        try { action(); }
        catch (T) { return; }
        throw new InvalidOperationException(message);
    }
}
