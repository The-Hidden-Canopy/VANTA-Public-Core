from vanta import LocalServices,NativeClient,PublicServicesV1,InvokeFn
import ctypes as c
s=LocalServices();s.add(1,1,lambda b:b);assert s.invoke(1,1,b'public')==b'public'
@InvokeFn
def echo(user,service,method,source,n,out,capacity,size):
    if n>capacity:return 3
    c.memmove(out,source,n);size[0]=n;return 0
api=PublicServicesV1(c.sizeof(PublicServicesV1),1,None,echo)
assert NativeClient(api,16).invoke(1,1,b'public')==b'public'
print('Public Python local and native services pass')
