// Standalone example module lifecycle, not a private engine provider.
use std::ffi::c_void;
#[no_mangle]pub extern "C" fn vanta_public_module_create()->*mut c_void{Box::into_raw(Box::new(0u64)).cast()}
/// # Safety
/// state must be the live exclusive pointer returned by create.
#[no_mangle]pub unsafe extern "C" fn vanta_public_module_tick(state:*mut c_void)->u32{if state.is_null(){return 0}let count=&mut *state.cast::<u64>();*count=count.saturating_add(1);1}
/// # Safety
/// state must be a live pointer returned by create, destroyed exactly once.
#[no_mangle]pub unsafe extern "C" fn vanta_public_module_destroy(state:*mut c_void){if !state.is_null(){drop(Box::from_raw(state.cast::<u64>()))}}
#[cfg(test)]mod tests{use super::*;#[test]fn lifecycle(){let p=vanta_public_module_create();unsafe{assert_eq!(vanta_public_module_tick(p),1);vanta_public_module_destroy(p);assert_eq!(vanta_public_module_tick(std::ptr::null_mut()),0);}}}
