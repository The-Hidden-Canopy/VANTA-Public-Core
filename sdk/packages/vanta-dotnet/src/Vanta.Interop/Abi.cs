using System.Runtime.InteropServices;
namespace Vanta.Interop;
[StructLayout(LayoutKind.Sequential)]
public struct PublicServicesV1 { public uint StructSize; public uint AbiVersion; public nint UserData; public nint Invoke; }
public static class Abi { public const uint PublicServicesVersion = 1; }
