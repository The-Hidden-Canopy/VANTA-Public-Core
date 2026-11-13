using System.Runtime.InteropServices;
using Vanta.Interop;
namespace Vanta.Game;
public sealed unsafe class NativeClient {
 [UnmanagedFunctionPointer(CallingConvention.Cdecl)] public delegate uint InvokeFn(nint user,ulong service,uint method,byte* request,uint requestSize,byte* response,uint capacity,uint* size);
 private readonly PublicServicesV1 api; private readonly InvokeFn invoke; private readonly int limit;
 // Application must retain callback and user data until the client is discarded.
 public NativeClient(PublicServicesV1 api,int limit=65536){if(limit<0 || api.StructSize<(uint)sizeof(PublicServicesV1)||api.AbiVersion!=Abi.PublicServicesVersion||api.Invoke==0)throw new ArgumentException("invalid public ABI");this.api=api;this.limit=limit;invoke=Marshal.GetDelegateForFunctionPointer<InvokeFn>(api.Invoke);}
 public byte[] Invoke(ulong service,uint method,ReadOnlySpan<byte> request){if(request.Length>limit)throw new ArgumentException("request too large");var input=request.ToArray();var output=new byte[limit];uint size=0;uint status;fixed(byte* p=input)fixed(byte* q=output){status=invoke(api.UserData,service,method,p,(uint)input.Length,q,(uint)limit,&size);}if(status!=0)throw new InvalidOperationException($"public service status {status}");if(size>(uint)limit)throw new InvalidOperationException("invalid response size");return output.AsSpan(0,(int)size).ToArray();}
}
