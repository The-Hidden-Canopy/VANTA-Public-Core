use std::ffi::c_void;
pub const PUBLIC_SERVICES_ABI:u32=1;
#[repr(C)]
#[derive(Clone,Copy)]
pub struct PublicServicesV1 {pub struct_size:u32,pub abi_version:u32,pub user_data:*mut c_void,pub invoke:Option<unsafe extern "C" fn(*mut c_void,u64,u32,*const u8,u32,*mut u8,u32,*mut u32)->u32>}
