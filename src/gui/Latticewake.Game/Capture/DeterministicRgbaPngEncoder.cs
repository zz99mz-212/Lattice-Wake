using System.Buffers.Binary;
using Latticewake.Game.Scene3D;

namespace Latticewake.Game.Capture;

/// <summary>
/// Small stored-deflate PNG encoder used only until a versioned native capture
/// writer is wired through the managed ABI. It consumes a copied frame and has
/// no session, renderer, or simulation dependency.
/// </summary>
internal static class DeterministicRgbaPngEncoder
{
    private const int StoredDeflateBlockBytes = 65_535;
    internal const int MaximumEncodedBytes = 8 * 1024 * 1024;

    internal static byte[] Encode(Scene3dPresentedFrame frame, CancellationToken cancellationToken)
    {
        ArgumentNullException.ThrowIfNull(frame);
        Scene3dFrameLayout layout = frame.Receipt.Layout;
        layout.Validate();
        int width = checked((int)layout.Width);
        int height = checked((int)layout.Height);
        int rowStride = checked((int)layout.RowStrideBytes);
        int packedRowBytes = checked(width * 4);
        int rawScanlineBytes = checked((packedRowBytes + 1) * height);
        int blockCount = checked((rawScanlineBytes + StoredDeflateBlockBytes - 1) / StoredDeflateBlockBytes);
        int encodedBytes = checked(8 + 25 + 12 + 2 + (blockCount * 5) + rawScanlineBytes + 4 + 12);
        if (encodedBytes > MaximumEncodedBytes)
        {
            throw new InvalidOperationException("The bounded diagnostic PNG would exceed its 8 MiB scratch budget.");
        }

        byte[] output = GC.AllocateUninitializedArray<byte>(encodedBytes);
        var writer = new Writer(output);
        writer.WriteBytes(new byte[] { 137, 80, 78, 71, 13, 10, 26, 10 });
        WriteChunk(writer, "IHDR", chunk =>
        {
            chunk.WriteUInt32BigEndian((uint)width);
            chunk.WriteUInt32BigEndian((uint)height);
            chunk.WriteByte(8);
            chunk.WriteByte(6);
            chunk.WriteByte(0);
            chunk.WriteByte(0);
            chunk.WriteByte(0);
        });
        WriteChunk(writer, "IDAT", chunk => WriteIdat(chunk, frame.Rgba, height, rowStride, packedRowBytes, rawScanlineBytes,
            cancellationToken));
        WriteChunk(writer, "IEND", static _ => { });
        if (writer.Position != output.Length)
        {
            throw new InvalidOperationException("The deterministic diagnostic PNG encoder wrote an unexpected byte count.");
        }

        return output;
    }

    private static void WriteIdat(Writer writer, byte[] rgba, int height, int rowStride, int packedRowBytes, int rawScanlineBytes,
        CancellationToken cancellationToken)
    {
        writer.WriteByte(0x78);
        writer.WriteByte(0x01);
        uint adlerA = 1;
        uint adlerB = 0;
        int emitted = 0;
        while (emitted < rawScanlineBytes)
        {
            cancellationToken.ThrowIfCancellationRequested();
            int blockLength = Math.Min(StoredDeflateBlockBytes, rawScanlineBytes - emitted);
            writer.WriteByte(emitted + blockLength == rawScanlineBytes ? (byte)1 : (byte)0);
            writer.WriteUInt16LittleEndian((ushort)blockLength);
            writer.WriteUInt16LittleEndian((ushort)~blockLength);
            for (int blockOffset = 0; blockOffset < blockLength; blockOffset++)
            {
                if ((blockOffset & 4095) == 0)
                {
                    cancellationToken.ThrowIfCancellationRequested();
                }

                int rawOffset = emitted + blockOffset;
                int scanline = packedRowBytes + 1;
                int row = rawOffset / scanline;
                int column = rawOffset % scanline;
                byte value = column == 0 ? (byte)0 : rgba[(row * rowStride) + column - 1];
                writer.WriteByte(value);
                adlerA = (adlerA + value) % 65_521U;
                adlerB = (adlerB + adlerA) % 65_521U;
            }

            emitted += blockLength;
        }

        writer.WriteUInt32BigEndian((adlerB << 16) | adlerA);
    }

    private static void WriteChunk(Writer writer, string type, Action<Writer> writeData)
    {
        int lengthPosition = writer.Position;
        writer.WriteUInt32BigEndian(0);
        int crcStart = writer.Position;
        writer.WriteAscii(type);
        writeData(writer);
        int dataLength = writer.Position - crcStart - 4;
        writer.WriteUInt32BigEndian(Crc32(writer.Buffer.AsSpan(crcStart, 4 + dataLength)));
        BinaryPrimitives.WriteUInt32BigEndian(writer.Buffer.AsSpan(lengthPosition, 4), checked((uint)dataLength));
    }

    private static uint Crc32(ReadOnlySpan<byte> bytes)
    {
        uint crc = uint.MaxValue;
        foreach (byte value in bytes)
        {
            crc ^= value;
            for (int bit = 0; bit < 8; bit++)
            {
                crc = (crc & 1) == 0 ? crc >> 1 : (crc >> 1) ^ 0xedb8_8320U;
            }
        }

        return ~crc;
    }

    private sealed class Writer
    {
        internal Writer(byte[] buffer) => Buffer = buffer;

        internal byte[] Buffer { get; }
        internal int Position { get; private set; }

        internal void WriteByte(byte value) => Buffer[Position++] = value;

        internal void WriteBytes(ReadOnlySpan<byte> values)
        {
            values.CopyTo(Buffer.AsSpan(Position));
            Position += values.Length;
        }

        internal void WriteAscii(string value)
        {
            foreach (char character in value)
            {
                WriteByte(checked((byte)character));
            }
        }

        internal void WriteUInt16LittleEndian(ushort value)
        {
            BinaryPrimitives.WriteUInt16LittleEndian(Buffer.AsSpan(Position, 2), value);
            Position += 2;
        }

        internal void WriteUInt32BigEndian(uint value)
        {
            BinaryPrimitives.WriteUInt32BigEndian(Buffer.AsSpan(Position, 4), value);
            Position += 4;
        }
    }
}
