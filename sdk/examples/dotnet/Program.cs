using Vanta.Game;
using Vanta.Interop;
using System.Runtime.InteropServices;
var s=new LocalServices(2);s.Add(1,1,b=>b);if(s.Invoke(1,1,new byte[]{1,2}).Length!=2)throw new Exception("echo");
try{s.Invoke(2,1,Array.Empty<byte>());throw new Exception("missing rejection");}catch(NotSupportedException){}
try{s.Invoke(1,1,new byte[]{1,2,3});throw new Exception("missing limit");}catch(ArgumentException){}
unsafe { NativeClient.InvokeFn callback=(user,service,method,p,n,q,c,size)=>{if(n>c)return 3;new ReadOnlySpan<byte>(p,(int)n).CopyTo(new Span<byte>(q,(int)c));*size=n;return 0;};
 var api=new PublicServicesV1{StructSize=(uint)sizeof(PublicServicesV1),AbiVersion=1,Invoke=Marshal.GetFunctionPointerForDelegate(callback)};
 var client=new NativeClient(api,2);if(client.Invoke(1,1,new byte[]{7,8})[1]!=8)throw new Exception("native echo");GC.KeepAlive(callback);}
Console.WriteLine("Public .NET local and native services pass");
