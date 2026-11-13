pub use vanta_sys as sys;
use std::collections::BTreeMap;
#[derive(Debug,PartialEq)] pub enum Error{Unsupported,Duplicate,TooLarge,Failed}
pub type Handler=Box<dyn Fn(&[u8])->Result<Vec<u8>,Error>>;
pub struct LocalServices{limit:usize,handlers:BTreeMap<(u64,u32),Handler>}
impl LocalServices{
 pub fn new(limit:usize)->Self{Self{limit,handlers:BTreeMap::new()}}
 pub fn add(&mut self,service:u64,method:u32,handler:Handler)->Result<(),Error>{
  if self.handlers.contains_key(&(service,method)){return Err(Error::Duplicate)}
  self.handlers.insert((service,method),handler);Ok(())
 }
 pub fn invoke(&self,service:u64,method:u32,request:&[u8])->Result<Vec<u8>,Error>{
  if request.len()>self.limit{return Err(Error::TooLarge)}
  let handler=self.handlers.get(&(service,method)).ok_or(Error::Unsupported)?;
  let result=handler(request)?;if result.len()>self.limit{return Err(Error::TooLarge)}Ok(result)
 }
}
#[cfg(test)]mod tests{use super::*;
 #[test]fn bounded_services(){let mut s=LocalServices::new(2);assert_eq!(s.invoke(1,1,&[]),Err(Error::Unsupported));s.add(1,1,Box::new(|b|Ok(b.to_vec()))).unwrap();assert_eq!(s.invoke(1,1,&[1,2]),Ok(vec![1,2]));assert_eq!(s.invoke(1,1,&[1,2,3]),Err(Error::TooLarge));assert_eq!(s.add(1,1,Box::new(|_|Ok(vec![]))),Err(Error::Duplicate));s.add(1,2,Box::new(|_|Ok(vec![1,2,3]))).unwrap();assert_eq!(s.invoke(1,2,&[]),Err(Error::TooLarge));}
}

// Caller guarantees callback/user-data lifetime; this wrapper owns response bytes.
pub struct NativeClient { api:sys::PublicServicesV1, limit:u32 }
impl NativeClient {
 /// # Safety
 /// The callback and user data must remain valid and obey the public C ABI.
 pub unsafe fn new(api:sys::PublicServicesV1,limit:u32)->Result<Self,Error>{
  if api.struct_size < std::mem::size_of::<sys::PublicServicesV1>() as u32 || api.abi_version != sys::PUBLIC_SERVICES_ABI || api.invoke.is_none(){return Err(Error::Failed)}
  Ok(Self{api,limit})
 }
 pub fn invoke(&self,service:u64,method:u32,request:&[u8])->Result<Vec<u8>,Error>{
  if request.len()>self.limit as usize{return Err(Error::TooLarge)}
  let mut result=vec![0u8;self.limit as usize];let mut size=0u32;
  let status=unsafe{(self.api.invoke.unwrap())(self.api.user_data,service,method,request.as_ptr(),request.len() as u32,result.as_mut_ptr(),self.limit,&mut size)};
  if status!=0{return Err(if status==1{Error::Unsupported}else{Error::Failed})}
  if size>self.limit{return Err(Error::TooLarge)} result.truncate(size as usize);Ok(result)
 }
}

#[cfg(test)]mod native_tests{use super::*;
 unsafe extern "C" fn echo(_: *mut std::ffi::c_void,_:u64,_:u32,p:*const u8,n:u32,q:*mut u8,c:u32,size:*mut u32)->u32{if n>c{return 3}std::ptr::copy_nonoverlapping(p,q,n as usize);*size=n;0}
 #[test]fn native_echo(){let api=sys::PublicServicesV1{struct_size:std::mem::size_of::<sys::PublicServicesV1>() as u32,abi_version:1,user_data:std::ptr::null_mut(),invoke:Some(echo)};let client=unsafe{NativeClient::new(api,2)}.unwrap();assert_eq!(client.invoke(1,1,b"ab"),Ok(b"ab".to_vec()));assert_eq!(client.invoke(1,1,b"abc"),Err(Error::TooLarge));}
}
