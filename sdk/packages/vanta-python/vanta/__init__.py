"""Standalone local services, no engine catalog or serialization."""
ABI_VERSION = 1
class LocalServices:
    def __init__(self, limit=65536):
        if not isinstance(limit,int) or limit < 0: raise ValueError("invalid limit")
        self.limit=limit; self._handlers={}
    @staticmethod
    def _key(service,method):
        if type(service) is not int or not 0 <= service < 2**64 or type(method) is not int or not 0 <= method < 2**32: raise ValueError("invalid service identity")
        return (service,method)
    def add(self, service, method, handler):
        if not callable(handler): raise TypeError("handler must be callable")
        key=self._key(service,method)
        if key in self._handlers: raise ValueError("duplicate service")
        self._handlers[key]=handler
    def invoke(self, service, method, request=b''):
        if not isinstance(request,bytes): raise TypeError("request must be bytes")
        if len(request)>self.limit: raise ValueError("request too large")
        handler=self._handlers.get(self._key(service,method))
        if handler is None: raise LookupError("unsupported service")
        result=handler(request)
        if not isinstance(result,bytes): raise TypeError("response must be bytes")
        if len(result)>self.limit: raise ValueError("response too large")
        return result

import ctypes as _c
InvokeFn = _c.CFUNCTYPE(_c.c_uint32, _c.c_void_p, _c.c_uint64, _c.c_uint32, _c.POINTER(_c.c_uint8), _c.c_uint32, _c.POINTER(_c.c_uint8), _c.c_uint32, _c.POINTER(_c.c_uint32))
class PublicServicesV1(_c.Structure):
    _fields_=[('struct_size',_c.c_uint32),('abi_version',_c.c_uint32),('user_data',_c.c_void_p),('invoke',InvokeFn)]
class NativeClient:
    """Application must retain callback/user-data lifetime; callbacks are trusted native code."""
    def __init__(self,api,limit=65536):
        if type(limit) is not int or not 0<=limit<2**32 or api.struct_size<_c.sizeof(PublicServicesV1) or api.abi_version!=ABI_VERSION or not api.invoke: raise ValueError('invalid public ABI')
        self.api=api;self.limit=limit
    def invoke(self,service,method,request=b''):
        LocalServices._key(service,method)
        if not isinstance(request,bytes) or len(request)>self.limit:raise ValueError('invalid request')
        source=(_c.c_uint8*len(request)).from_buffer_copy(request);out=(_c.c_uint8*self.limit)();size=_c.c_uint32()
        status=self.api.invoke(self.api.user_data,service,method,source,len(request),out,self.limit,_c.byref(size))
        if status:raise RuntimeError(f'public service status {status}')
        if size.value>self.limit:raise ValueError('invalid response size')
        return bytes(out[:size.value])
