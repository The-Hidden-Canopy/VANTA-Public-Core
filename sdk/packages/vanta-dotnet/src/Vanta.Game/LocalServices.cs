namespace Vanta.Game;
// Caller-owned, externally serialized handlers. Not a sandbox or wire protocol.
public sealed class LocalServices {
 private readonly int limit;
 private readonly Dictionary<(ulong,uint),Func<byte[],byte[]>> handlers = new();
 public LocalServices(int limit=65536){if(limit<0)throw new ArgumentOutOfRangeException(nameof(limit));this.limit=limit;}
 public void Add(ulong service,uint method,Func<byte[],byte[]> handler){ArgumentNullException.ThrowIfNull(handler);handlers.Add((service,method),handler);}
 public byte[] Invoke(ulong service,uint method,ReadOnlySpan<byte> request){
  if(request.Length>limit)throw new ArgumentException("request too large");
  if(!handlers.TryGetValue((service,method),out var handler))throw new NotSupportedException("unsupported service");
  var result=handler(request.ToArray());
  if(result is null || result.Length>limit)throw new InvalidOperationException("invalid response");
  return (byte[])result.Clone();
 }
}
