import assert from 'node:assert/strict'
import { after, before, test } from 'node:test'

import { openLink } from '../link.mjs'
import { loadOip } from '../oip.mjs'
import { allPoints } from '../points.mjs'
import { startModbusServer } from './modbus-server.mjs'

let oip
let server
let link
before(async () => { oip = await loadOip() })
after(async () => {
  await link?.close()
  await server?.close()
})

async function until(pred, ms, what) {
  const end = performance.now() + ms
  while (!pred()) {
    assert.ok(performance.now() < end, `${ms} ms以内に起きなかった: ${what}`)
    await new Promise((r) => setTimeout(r, 5))
  }
}

const on = (commands) => Object.keys(commands).filter((name) => commands[name])

test('入力は5語まとめて、正しいビットに書く', async () => {
  server = await startModbusServer([0x0004, 0, 0, 0])
  link = await openLink(oip, allPoints(), { host: '127.0.0.1', port: server.port })
  link.write({ '%IX1.0': true })
  await until(() => server.writes.at(-1)?.words[0] === 0x0100, 1000, '%IX1.0 の書き込み')
  assert.deepEqual(server.writes.at(-1), { first: 0, words: [0x0100, 0, 0, 0, 0] })
  assert.ok(link.connected())
})

test('出力は64点あり、ONの1点だけがtrue', async () => {
  await until(() => on(link.commands()).length > 0, 1000, '出力の読み取り')
  assert.equal(Object.keys(link.commands()).length, 64)
  assert.deepEqual(on(link.commands()), ['%QX0.2'])
})

test('相手が止まると、1.5秒以内に64点ともfalse', async () => {
  await server.close()
  await until(() => on(link.commands()).length === 0, 1500, '出力が全部OFF')
  assert.equal(Object.keys(link.commands()).length, 64)
  assert.ok(!link.connected())
})
