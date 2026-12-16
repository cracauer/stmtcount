// expect 7
interface P { x: number; y: string }   // 1 (interface) ... members: 2 => 3
export async function g(): Promise<void> {   // 1
  const v: number[] = [1, 2]               // 1
  await h(v)                               // 1
}
type T = { a: number }                     // 1
