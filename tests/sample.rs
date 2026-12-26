#![allow(dead_code)]
// expect 44
use std::{fmt, io::{self, Read}};        // 1
/// Doc comment; not code
#[derive(Debug, Clone)]
struct P { x: i32, y: [u8; 3] }          // 1 (fields do not count)
enum E { A, B(i32), C { z: i32 } }       // 1
struct Unit;                             // 1
/* outer; /* nested; */ still comment; */
impl<'a> fmt::Display for W<'a> {        // 1
    fn fmt(&self, f: &mut F) -> R {      // 1
        write!(f, "{};", self.0)         // 1 (final expression)
    }
}
trait T { fn a(&self); const N: u8 = b';'; }  // 1 + 2 = 3
macro_rules! m { ($x:expr) => { $x; $x; }; }  // 1
const fn f(n: i32) -> i32 {              // 1
    let s = "multi;
        line; string";                   // 1
    let r = r#"raw "; quoted"#;          // 1
    let (c, q) = (';', '\'');            // 1
    let p = P { x: 1, y: [0; 3] };       // 1
    let P { x, .. } = p;                 // 1
    let v = if x > 1 { 2 } else { 3 };   // let + if + 2 values = 4
    let Some(w) = g() else { return 0 }; // let + return = 2
    if let E::C { z } = e { h(z); } else if x == 2 {}  // if + h + if = 3
    'outer: for P { x, .. } in list {    // 1
        while x < 3 { break 'outer; }    // while + break = 2
    }
    loop { unsafe { k(); } }             // loop + k = 2
    match e {                            // 1
        E::A => 1,                       // 1
        E::B(n) if n > 1 => { a(); b() } // 2
        E::C { z } => match z { _ => 0 },  // match + 0 = 2
        _ => return 7,                   // 1
    };
    list.iter().map(|a| a + 1).for_each(|b| { c(b); d(b) });  // 1 + 2 = 3
    let t: Box<dyn for<'b> Fn(&'b u8)> = Box::new(|_| -> () { u() });  // let + u = 2
    ;                                    // empty: 0
    n + 1                                // 1
}
