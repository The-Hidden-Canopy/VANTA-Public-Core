fn main(){let mut s=vanta::LocalServices::new(65536);s.add(1,1,Box::new(|b|Ok(b.to_vec()))).unwrap();assert_eq!(s.invoke(1,1,b"public").unwrap(),b"public");println!("Public Rust services ready");}
