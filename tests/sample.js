// expect 17
import { a, b } from './x'            // 1
const re = /a;b\/c/g                 // 1
const s = `x; ${ {k: 1}.k ; } y`      // 1
let o = {                            // 1 (whole object)
  p: 1,
  q() { return 2 },                  // 1 (return)
}
function f(x) {                      // 1
  if (x)                             // 1
    return x
      .map(y => y * 2)               // 1 (chained return)
  for (const k of o) { console.log(k) }  // 2
  do { x-- } while (x > 0)           // 2
  try { g() } catch (e) { h() } finally { }  // try, g, catch, h = 4
}
f(1)                                 // 1
