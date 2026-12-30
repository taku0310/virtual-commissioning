// 144点すべての番地。シーンを使わずに、1点ずつ読み書きを確かめるために使う。
const INPUT_BYTES = 10
const OUTPUT_BYTES = 8

const bits = (area, bytes) =>
  Array.from({ length: bytes * 8 }, (_, n) => ({ name: `%${area}X${Math.floor(n / 8)}.${n % 8}`, type: 'BOOL' }))

export const inputPoints = () => bits('I', INPUT_BYTES)
export const allPoints = () => [...inputPoints(), ...bits('Q', OUTPUT_BYTES)]
